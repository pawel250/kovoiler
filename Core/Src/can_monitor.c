/**
  * @file    can_monitor.c
  * @brief   CAN monitor (sniffer). See can_monitor.h for the commands and the procedure.
  *
  * Every received frame updates an entry in a table sorted by ID (binary search):
  * last data, count, time of the first and last frame, and a noise mask.
  *
  * learn: bits that change during the learn period are added to the noise mask
  *        (the mask is only cleared by "can clear", so learning can be repeated).
  * watch: a frame is printed when a bit outside the noise mask differs from the
  *        data printed last time for that ID ("shown"), or when its length changes.
  *        Printing is limited to one line per ID every WATCH_MIN_INTERVAL_MS; a change
  *        in between is not lost, it is printed with the next frame of that ID.
  *        IDs not seen before are printed as NEW.
  * dump:  every frame, candump log format "(seconds) can0 ID#DATA", which can-utils,
  *        SavvyCAN and python-can read. Needs the 1 Mbit/s console: one line is ~35 bytes,
  *        so ~2800 frames/s.
  *
  * The serial output is blocking, so a slow terminal delays the main loop; frames are
  * then lost in the CAN queue and counted ("can" shows the counters).
  */
#include "can_monitor.h"
#include "can_bus.h"
#include "console.h"
#include "obd.h"
#include "serial.h"
#include "vehicle_data.h"
#include <stdio.h>
#include <string.h>

#define MAX_IDS                 128U
#define WATCH_MIN_INTERVAL_MS   50U
#define RATE_WINDOW_MS          1000U
#define EXTENDED_KEY_FLAG       0x80000000U   /* extended IDs sort after standard ones */

typedef struct
{
  uint32_t key;           /* id, | EXTENDED_KEY_FLAG for 29-bit */
  uint8_t  length;
  bool     remote;
  uint8_t  data[8];
  uint8_t  shown[8];      /* data printed last by watch */
  uint8_t  shown_length;
  uint8_t  noise[8];      /* bits that changed during learn */
  uint32_t count;
  uint32_t first_ms;
  uint32_t last_ms;
  uint32_t shown_ms;
} id_entry_t;

typedef enum
{
  OUTPUT_NONE,
  OUTPUT_LEARN,
  OUTPUT_WATCH,
  OUTPUT_DUMP
} output_t;

static struct
{
  bool       active;
  output_t   output;
  uint32_t   filter_key;        /* CAN_MONITOR_ANY_ID or one key */
  uint32_t   learn_end_ms;
  bool       learned;
  bool       table_full;
  uint32_t   rate_start_ms;
  uint32_t   rate_start_frames;
  uint32_t   frames_per_s;
  uint32_t   count;
  id_entry_t table[MAX_IDS];
} mon;

static void        handle_frame(const can_frame_t *frame);
static id_entry_t *find_or_add(uint32_t key, bool *added);
static void        update_rate(uint32_t now_ms);
static void        print_watch(id_entry_t *entry, const can_frame_t *frame, bool added);
static void        print_dump(const can_frame_t *frame);
static uint32_t    frame_key(const can_frame_t *frame);
static int         format_id(char *out, uint32_t key);
static char       *put_hex(char *out, uint32_t value, uint32_t digits);

void can_monitor_start(void)
{
  if (mon.active)
  {
    return;
  }

  obd_suspend();
  can_bus_set_listen_only(true);
  mon.active = true;
  mon.output = OUTPUT_NONE;
  mon.rate_start_ms = HAL_GetTick();
  mon.frames_per_s = 0U;
  serial_write("CAN monitor ON: listen-only, nothing is sent, OBD stopped (oiler paused)\r\n");
}

void can_monitor_stop(void)
{
  if (!mon.active)
  {
    return;
  }

  mon.output = OUTPUT_NONE;
  mon.active = false;
  can_bus_set_listen_only(false);
  obd_resume();
  serial_write("CAN monitor OFF: normal mode, OBD running\r\n");
}

bool can_monitor_is_active(void)
{
  return mon.active;
}

void can_monitor_clear(void)
{
  mon.count = 0U;
  mon.learned = false;
  mon.table_full = false;
}

void can_monitor_learn(uint32_t seconds)
{
  can_monitor_start();
  mon.learn_end_ms = HAL_GetTick() + (seconds * 1000U);
  mon.output = OUTPUT_LEARN;
  serial_printf("Learning noise for %lu s, do not touch anything (any key stops)...\r\n",
                (unsigned long)seconds);
}

void can_monitor_watch(uint32_t id)
{
  can_monitor_start();
  if (!mon.learned)
  {
    serial_write("Hint: run 'can learn' first, otherwise counters and RPM flood the output\r\n");
  }

  /* Changes are reported against the current data, not against old ones. */
  for (uint32_t i = 0U; i < mon.count; i++)
  {
    id_entry_t *entry = &mon.table[i];
    (void)memcpy(entry->shown, entry->data, sizeof(entry->shown));
    entry->shown_length = entry->length;
  }

  mon.filter_key = id;
  mon.output = OUTPUT_WATCH;
  serial_write("Watching changes, press the buttons one by one (any key stops)\r\n"
               "  time s     ID          len data                     changed bytes: old>new\r\n");
}

void can_monitor_dump(uint32_t id)
{
  can_monitor_start();
  mon.filter_key = id;
  mon.output = OUTPUT_DUMP;
  serial_write("Dump in candump log format (any key stops)\r\n");
}

bool can_monitor_is_busy(void)
{
  return mon.active && (mon.output != OUTPUT_NONE);
}

void can_monitor_stop_output(void)
{
  if (mon.output == OUTPUT_LEARN)
  {
    mon.learned = true;
  }
  mon.output = OUTPUT_NONE;
}

void can_monitor_get_status(can_monitor_status_t *status)
{
  status->active = mon.active;
  status->ids = mon.count;
  status->table_full = mon.table_full;
  status->frames_per_s = mon.frames_per_s;
  status->learned = mon.learned;
}

void can_monitor_print_ids(void)
{
  char text[16];

  can_monitor_start();
  serial_printf("%lu IDs%s\r\n", (unsigned long)mon.count, mon.table_full ? " (table full, some not stored)" : "");
  serial_write("ID          len  count     period  data                     noise mask\r\n");

  for (uint32_t i = 0U; i < mon.count; i++)
  {
    const id_entry_t *entry = &mon.table[i];
    char line[112];
    char *p = line;
    const uint32_t period_ms = (entry->count > 1U) ?
                               ((entry->last_ms - entry->first_ms) / (entry->count - 1U)) : 0U;

    (void)format_id(text, entry->key);
    p += snprintf(p, 48, "%-11s %u  %-9lu %5lu ms  ", text, (unsigned int)entry->length,
                  (unsigned long)entry->count, (unsigned long)period_ms);
    for (uint32_t b = 0U; b < 8U; b++)
    {
      if (b < entry->length)
      {
        p = put_hex(p, entry->data[b], 2U);
        *p++ = ' ';
      }
      else
      {
        *p++ = ' '; *p++ = ' '; *p++ = ' ';
      }
    }
    *p++ = ' ';
    for (uint32_t b = 0U; b < entry->length; b++)
    {
      p = put_hex(p, entry->noise[b], 2U);
    }
    *p++ = '\r';
    *p++ = '\n';
    *p = '\0';
    serial_write(line);
  }
}

void can_monitor_poll(uint32_t now_ms)
{
  can_frame_t frame;

  if (!mon.active)
  {
    return;
  }

  while (can_bus_receive(&frame))
  {
    handle_frame(&frame);
  }

  update_rate(now_ms);

  if ((mon.output == OUTPUT_LEARN) && ((int32_t)(now_ms - mon.learn_end_ms) >= 0))
  {
    uint32_t noisy = 0U;

    for (uint32_t i = 0U; i < mon.count; i++)
    {
      for (uint32_t b = 0U; b < 8U; b++)
      {
        if (mon.table[i].noise[b] != 0U)
        {
          noisy++;
          break;
        }
      }
    }
    mon.output = OUTPUT_NONE;
    mon.learned = true;
    serial_printf("\r\nLearn done: %lu IDs, %lu of them with changing bits. Now 'can watch'.\r\n",
                  (unsigned long)mon.count, (unsigned long)noisy);
    console_prompt();
  }
}

static void handle_frame(const can_frame_t *frame)
{
  const uint32_t key = frame_key(frame);
  bool added = false;
  id_entry_t *entry = find_or_add(key, &added);

  vehicle_data_handle_frame(frame);   /* voltage and odometer stay current while monitoring */

  if (mon.output == OUTPUT_DUMP)
  {
    if ((mon.filter_key == CAN_MONITOR_ANY_ID) || (mon.filter_key == key))
    {
      print_dump(frame);
    }
  }

  if (entry == NULL)
  {
    return;   /* table full */
  }

  if (added)
  {
    entry->first_ms = frame->time_ms;
    (void)memcpy(entry->shown, frame->data, sizeof(entry->shown));
    entry->shown_length = frame->length;
  }
  else if (mon.output == OUTPUT_LEARN)
  {
    for (uint32_t b = 0U; b < 8U; b++)
    {
      entry->noise[b] |= (uint8_t)(entry->data[b] ^ frame->data[b]);
    }
  }
  else
  {
    /* nothing to learn */
  }

  if ((mon.output == OUTPUT_WATCH) &&
      ((mon.filter_key == CAN_MONITOR_ANY_ID) || (mon.filter_key == key)))
  {
    print_watch(entry, frame, added);
  }

  entry->length = frame->length;
  entry->remote = frame->remote;
  (void)memcpy(entry->data, frame->data, sizeof(entry->data));
  entry->count++;
  entry->last_ms = frame->time_ms;
}

/* Binary search in the table sorted by key; a missing key is inserted in place. */
static id_entry_t *find_or_add(uint32_t key, bool *added)
{
  uint32_t low = 0U;
  uint32_t high = mon.count;

  while (low < high)
  {
    const uint32_t middle = (low + high) / 2U;

    if (mon.table[middle].key == key)
    {
      return &mon.table[middle];
    }
    if (mon.table[middle].key < key)
    {
      low = middle + 1U;
    }
    else
    {
      high = middle;
    }
  }

  if (mon.count >= MAX_IDS)
  {
    mon.table_full = true;
    return NULL;
  }

  (void)memmove(&mon.table[low + 1U], &mon.table[low], (mon.count - low) * sizeof(id_entry_t));
  mon.count++;
  (void)memset(&mon.table[low], 0, sizeof(id_entry_t));
  mon.table[low].key = key;
  *added = true;
  return &mon.table[low];
}

static void update_rate(uint32_t now_ms)
{
  if ((now_ms - mon.rate_start_ms) >= RATE_WINDOW_MS)
  {
    can_bus_status_t status;

    can_bus_get_status(&status);
    mon.frames_per_s = ((status.rx_frames - mon.rate_start_frames) * 1000U) / (now_ms - mon.rate_start_ms);
    mon.rate_start_frames = status.rx_frames;
    mon.rate_start_ms = now_ms;
  }
}

/*
 * "  12.345  0x2A0       8   00 00 10 00 00 00 00 00   b2:00>10"
 * A NEW ID prints its data without changes.
 */
static void print_watch(id_entry_t *entry, const can_frame_t *frame, bool added)
{
  char line[160];
  char *p = line;
  bool changed = added || (frame->length != entry->shown_length);

  for (uint32_t b = 0U; (b < 8U) && !changed; b++)
  {
    changed = ((uint8_t)((frame->data[b] ^ entry->shown[b]) & (uint8_t)~entry->noise[b]) != 0U);
  }
  if (!changed)
  {
    return;
  }
  if (!added && ((frame->time_ms - entry->shown_ms) < WATCH_MIN_INTERVAL_MS))
  {
    return;   /* printed with a later frame */
  }

  p += snprintf(p, 24, "%5lu.%03lu  ", (unsigned long)(frame->time_ms / 1000U),
                (unsigned long)(frame->time_ms % 1000U));
  p += format_id(p, entry->key);
  while (p < &line[23])
  {
    *p++ = ' ';
  }
  *p++ = (char)('0' + frame->length);
  *p++ = ' ';
  *p++ = ' ';
  for (uint32_t b = 0U; b < 8U; b++)
  {
    if (b < frame->length)
    {
      p = put_hex(p, frame->data[b], 2U);
      *p++ = ' ';
    }
    else
    {
      *p++ = ' '; *p++ = ' '; *p++ = ' ';
    }
  }
  *p++ = ' ';

  if (added)
  {
    (void)strcpy(p, " NEW ID");
    p += strlen(p);
  }
  else
  {
    for (uint32_t b = 0U; b < 8U; b++)
    {
      if ((uint8_t)((frame->data[b] ^ entry->shown[b]) & (uint8_t)~entry->noise[b]) != 0U)
      {
        *p++ = ' ';
        *p++ = 'b';
        *p++ = (char)('0' + b);
        *p++ = ':';
        p = put_hex(p, entry->shown[b], 2U);
        *p++ = '>';
        p = put_hex(p, frame->data[b], 2U);
      }
    }
    if (frame->length != entry->shown_length)
    {
      p += snprintf(p, 16, " len %u>%u", (unsigned int)entry->shown_length, (unsigned int)frame->length);
    }
  }
  *p++ = '\r';
  *p++ = '\n';
  *p = '\0';
  serial_write(line);

  (void)memcpy(entry->shown, frame->data, sizeof(entry->shown));
  entry->shown_length = frame->length;
  entry->shown_ms = frame->time_ms;
}

/* "(12.345000) can0 2A0#0011223344556677" or "... 18FF1234#R" */
static void print_dump(const can_frame_t *frame)
{
  char line[64];
  char *p = line;
  uint32_t seconds = frame->time_ms / 1000U;
  char digits[10];
  uint32_t n = 0U;

  *p++ = '(';
  do
  {
    digits[n++] = (char)('0' + (seconds % 10U));
    seconds /= 10U;
  } while (seconds != 0U);
  while (n > 0U)
  {
    *p++ = digits[--n];
  }
  *p++ = '.';
  const uint32_t ms = frame->time_ms % 1000U;
  *p++ = (char)('0' + (ms / 100U));
  *p++ = (char)('0' + ((ms / 10U) % 10U));
  *p++ = (char)('0' + (ms % 10U));
  (void)memcpy(p, "000) can0 ", 10U);
  p += 10;
  p = put_hex(p, frame->id, frame->extended ? 8U : 3U);
  *p++ = '#';
  if (frame->remote)
  {
    *p++ = 'R';
  }
  else
  {
    for (uint32_t b = 0U; b < frame->length; b++)
    {
      p = put_hex(p, frame->data[b], 2U);
    }
  }
  *p++ = '\r';
  *p++ = '\n';
  *p = '\0';
  serial_write(line);
}

static uint32_t frame_key(const can_frame_t *frame)
{
  return frame->extended ? (frame->id | EXTENDED_KEY_FLAG) : frame->id;
}

/* "0x2A0" or "0x18FF1234x" (x = extended); returns the number of characters. */
static int format_id(char *out, uint32_t key)
{
  char *p = out;
  const bool extended = (key & EXTENDED_KEY_FLAG) != 0U;

  *p++ = '0';
  *p++ = 'x';
  p = put_hex(p, key & ~EXTENDED_KEY_FLAG, extended ? 8U : 3U);
  if (extended)
  {
    *p++ = 'x';
  }
  *p = '\0';
  return (int)(p - out);
}

static char *put_hex(char *out, uint32_t value, uint32_t digits)
{
  static const char hex[] = "0123456789ABCDEF";

  for (uint32_t i = digits; i > 0U; i--)
  {
    out[i - 1U] = hex[value & 0xFU];
    value >>= 4;
  }
  return out + digits;
}
