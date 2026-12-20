package pl.kovoiler.app

import android.app.Application
import pl.kovoiler.app.link.LinkManager

class KovoilerApp : Application() {
    lateinit var link: LinkManager
        private set

    override fun onCreate() {
        super.onCreate()
        link = LinkManager(this, Prefs(this))
    }
}
