package com.snapmaker.orca.mobile

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Tab
import androidx.compose.material3.TabRow
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.snapmaker.orca.mobile.ui.InfoTab
import com.snapmaker.orca.mobile.ui.ModelTab
import com.snapmaker.orca.mobile.ui.PresetsTab
import com.snapmaker.orca.mobile.ui.PreviewTab

class MainActivity : ComponentActivity() {
    private lateinit var app: AppState

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        app = AppState(applicationContext)
        app.start()
        setContent {
            MaterialTheme(colorScheme = if (isSystemInDarkTheme()) darkColorScheme() else lightColorScheme()) {
                Surface(Modifier.fillMaxSize()) { AppScreen(app) }
            }
        }
    }
}

private val TABS = listOf("预设", "模型", "预览", "信息")

@Composable
private fun AppScreen(app: AppState) {
    var tab by remember { mutableIntStateOf(0) }
    val snackbar = remember { SnackbarHostState() }
    // SAF returns a content uri; the app copies it into the cache before the engine opens it.
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) app.importModel(uri)
    }

    LaunchedEffect(app.toast, app.error) {
        val message = app.error ?: app.toast ?: return@LaunchedEffect
        // Clear first: otherwise the state write cancels this very effect while the snackbar is shown.
        if (app.error != null) app.error = null else app.toast = null
        snackbar.showSnackbar(message)
    }

    Scaffold(snackbarHost = { SnackbarHost(snackbar) }) { padding ->
        Column(Modifier.fillMaxSize().padding(padding)) {
            TabRow(selectedTabIndex = tab) {
                TABS.forEachIndexed { index, title ->
                    Tab(selected = tab == index, onClick = { tab = index }, text = { Text(title) })
                }
            }
            if (app.catalog == null || app.config == null) {
                Waiting(app.status)
                return@Column
            }
            if (app.busy) Text("处理中…", Modifier.padding(16.dp, 6.dp), style = MaterialTheme.typography.labelMedium)
            when (tab) {
                0 -> PresetsTab(app)
                1 -> ModelTab(app) { picker.launch(arrayOf("*/*")) }
                2 -> PreviewTab(app)
                else -> InfoTab(app)
            }
        }
    }
}

@Composable
private fun Waiting(status: String) {
    Column(
        Modifier.fillMaxWidth().padding(top = 80.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
    ) {
        CircularProgressIndicator()
        Spacer(Modifier.height(16.dp))
        Text(status)
    }
}
