package studio.tesseract.equalizerx.ui

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.SystemBarStyle
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.sp
import studio.tesseract.equalizerx.dsp.SoundSettings

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        SoundSettings.init(this)
        // Light icons on the dark background.
        enableEdgeToEdge(SystemBarStyle.dark(android.graphics.Color.TRANSPARENT),
            SystemBarStyle.dark(android.graphics.Color.TRANSPARENT))
        setContent {
            EqxTheme {
                var tab by rememberSaveable { mutableIntStateOf(0) }
                val tabs = listOf("▶" to "Player", "≋" to "Equalizador", "⇶" to "Controle do PC")
                Scaffold(
                    containerColor = Eqx.bg,
                    bottomBar = {
                        NavigationBar(containerColor = Eqx.panel) {
                            tabs.forEachIndexed { i, (glyph, label) ->
                                NavigationBarItem(
                                    selected = tab == i,
                                    onClick = { tab = i },
                                    icon = { Text(glyph, fontSize = 20.sp) },
                                    label = { Text(label) },
                                    colors = NavigationBarItemDefaults.colors(
                                        selectedTextColor = Eqx.cyan, indicatorColor = Eqx.panelAlt,
                                        unselectedTextColor = Eqx.textMuted,
                                    ),
                                )
                            }
                        }
                    },
                ) { padding ->
                    Box(Modifier.fillMaxSize().padding(padding)) {
                        when (tab) {
                            0 -> PlayerScreen()
                            1 -> EqScreen()
                            else -> RemoteScreen()
                        }
                    }
                }
            }
        }
    }
}

