package com.keepebble.companion.ui

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.Lightbulb
import androidx.compose.material.icons.filled.RadioButtonUnchecked
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Star
import androidx.compose.material.icons.filled.StarBorder
import androidx.compose.material.icons.filled.Watch
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.keepebble.companion.KeepebbleApplication
import com.keepebble.companion.data.KeepRepository
import com.keepebble.companion.data.KeepUiState
import com.keepebble.companion.pebble.BackgroundReliabilityHelper
import com.keepebble.companion.pebble.EmulatorBridgeClient
import com.keepebble.companion.pebble.KeepSyncForegroundService
import com.keepebble.companion.pebble.WatchSyncDispatcher
import com.keepebble.core.keep.KeepChecklist
import com.keepebble.core.keep.KeepColor
import com.keepebble.core.keep.KeepSyncClient
import com.keepebble.core.keep.NewItemPlacement
import com.keepebble.core.protocol.PebbleProtocol
import io.rebble.pebblekit2.client.DefaultPebbleInfoRetriever
import io.rebble.pebblekit2.model.ConnectedWatch
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.catch
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.launch
import java.text.DateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.roundToInt

private val KeepYellow = Color(0xFFF2C200)
private val PebbleNavy = Color(0xFF1A2230)
private val KeepScheme = lightColorScheme(
    primary = PebbleNavy,
    onPrimary = Color.White,
    secondary = KeepYellow,
    onSecondary = Color.Black,
    surface = Color(0xFFF4F2EB),
    background = Color(0xFFEEECE2),
)

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val app = application as KeepebbleApplication

        setContent {
            MaterialTheme(colorScheme = KeepScheme) {
                KeepebbleScreen(
                    repository = app.keepRepository,
                    dispatcher = app.watchSyncDispatcher,
                    bridgeClient = app.emulatorBridgeClient,
                )
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun KeepebbleScreen(
    repository: KeepRepository,
    dispatcher: WatchSyncDispatcher,
    bridgeClient: EmulatorBridgeClient,
) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val uiState by repository.uiState.collectAsStateWithLifecycle()
    val bridgeEnabled by bridgeClient.enabled.collectAsStateWithLifecycle()
    val bridgeUrl by bridgeClient.bridgeUrl.collectAsStateWithLifecycle()
    val bridgeWatchName by bridgeClient.connectedWatchName.collectAsStateWithLifecycle()
    val bridgeError by bridgeClient.lastBridgeError.collectAsStateWithLifecycle()

    val infoRetriever = remember(context) { DefaultPebbleInfoRetriever(context) }
    val connectedWatches by remember(infoRetriever) {
        infoRetriever.getConnectedWatches()
            .catch { emit(emptyList()) }
            .flowOn(Dispatchers.IO)
    }.collectAsStateWithLifecycle(initialValue = emptyList())

    val lifecycleOwner = LocalLifecycleOwner.current
    var batteryUnrestricted by remember {
        mutableStateOf(BackgroundReliabilityHelper.isIgnoringBatteryOptimizations(context))
    }
    DisposableEffect(lifecycleOwner, context) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_RESUME) {
                batteryUnrestricted = BackgroundReliabilityHelper.isIgnoringBatteryOptimizations(context)
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
    }

    val notificationPermLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.RequestPermission(),
    ) {
        if (uiState.preferences.keepAliveServiceEnabled) {
            KeepSyncForegroundService.startAlwaysOn(context)
        }
    }

    var emailInput by remember { mutableStateOf(uiState.email.orEmpty()) }
    var masterTokenInput by remember { mutableStateOf("") }
    var showAdvancedToken by remember { mutableStateOf(false) }
    var newItemText by remember { mutableStateOf("") }
    var watchStatusNote by remember { mutableStateOf<String?>(null) }
    var bridgeUrlInput by remember(bridgeUrl) { mutableStateOf(bridgeUrl) }

    val webSignInLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.StartActivityForResult(),
    ) { result ->
        if (result.resultCode == Activity.RESULT_OK) {
            val token = result.data?.getStringExtra(GoogleSignInActivity.EXTRA_OAUTH_TOKEN)
            val returnedEmail = result.data?.getStringExtra(GoogleSignInActivity.EXTRA_EMAIL)
                ?.ifBlank { emailInput }
                .orEmpty()
            if (!token.isNullOrBlank() && returnedEmail.isNotBlank()) {
                scope.launch {
                    repository.signInWithOAuthCookie(returnedEmail, token)
                }
            }
        }
    }

    val activeChecklist = remember(uiState.checklists, uiState.preferences.defaultListId) {
        KeepSyncClient.findDefaultChecklist(
            lists = uiState.checklists,
            preferredListId = uiState.preferences.defaultListId,
            defaultTitle = "Shopping List",
        )
    }

    val triggerManualSync: () -> Unit = {
        scope.launch {
            val res = repository.syncNow(forceFull = true)
            res.onSuccess { fresh ->
                if (connectedWatches.isNotEmpty() || bridgeEnabled) {
                    val visible = repository.getWatchVisibleLists(fresh)
                    val active = repository.resolveActiveList(visible, null)
                    val latestPrefs = repository.getWatchPreferences()
                    dispatcher.sendListsAndActiveItems(
                        visibleLists = visible,
                        activeList = active,
                        showChecked = latestPrefs.showCheckedOnWatch,
                    )
                }
            }
        }
    }

    Scaffold(
        topBar = {
            TopAppBar(
                colors = TopAppBarDefaults.topAppBarColors(
                    containerColor = KeepYellow,
                    titleContentColor = Color.Black,
                ),
                title = {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(
                            imageVector = Icons.Default.Lightbulb,
                            contentDescription = null,
                            tint = Color.Black,
                        )
                        Spacer(Modifier.width(8.dp))
                        Text("Keepebble", fontWeight = FontWeight.Bold)
                    }
                },
                actions = {
                    if (uiState.signedIn) {
                        IconButton(
                            onClick = triggerManualSync,
                            enabled = !uiState.syncing,
                        ) {
                            if (uiState.syncing) {
                                CircularProgressIndicator(
                                    modifier = Modifier.size(20.dp),
                                    strokeWidth = 2.dp,
                                    color = Color.Black,
                                )
                            } else {
                                Icon(Icons.Default.Refresh, contentDescription = "Sync Keep")
                            }
                        }
                    }
                },
            )
        },
    ) { padding ->
        LazyColumn(
            modifier = Modifier
                .fillMaxSize()
                .padding(padding)
                .padding(horizontal = 16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            item { Spacer(Modifier.height(4.dp)) }

            // 1. Pebble Watch Connection Card
            item {
                WatchConnectionCard(
                    watches = connectedWatches,
                    bridgeEnabled = bridgeEnabled,
                    bridgeUrl = bridgeUrlInput,
                    bridgeWatchName = bridgeWatchName,
                    bridgeError = bridgeError,
                    statusNote = watchStatusNote,
                    canPush = uiState.signedIn && uiState.checklists.isNotEmpty(),
                    onBridgeUrlChange = {
                        bridgeUrlInput = it
                        bridgeClient.setBridgeUrl(it)
                    },
                    onToggleBridge = { enabled ->
                        bridgeClient.setEnabled(enabled, bridgeUrlInput)
                    },
                    onLaunchWatch = {
                        scope.launch {
                            val ok = dispatcher.launchWatchapp()
                            watchStatusNote = if (ok) "Launched Keepebble on watch" else "Could not reach Pebble app"
                        }
                    },
                    onPushToWatch = {
                        scope.launch {
                            val visible = repository.getWatchVisibleLists(uiState.checklists)
                            dispatcher.sendListsAndActiveItems(
                                visibleLists = visible,
                                activeList = activeChecklist,
                                showChecked = uiState.preferences.showCheckedOnWatch,
                            )
                            watchStatusNote = "Pushed ${visible.size} list(s) to watch"
                        }
                    },
                )
            }

            // 2. Background Sync & Battery Optimization Card
            item {
                BackgroundReliabilityCard(
                    batteryUnrestricted = batteryUnrestricted,
                    keepAliveEnabled = uiState.preferences.keepAliveServiceEnabled,
                    onToggleKeepAlive = { enabled ->
                        repository.setKeepAliveServiceEnabled(enabled)
                        if (enabled) {
                            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
                                ContextCompat.checkSelfPermission(
                                    context,
                                    Manifest.permission.POST_NOTIFICATIONS,
                                ) != PackageManager.PERMISSION_GRANTED
                            ) {
                                notificationPermLauncher.launch(Manifest.permission.POST_NOTIFICATIONS)
                            }
                            KeepSyncForegroundService.startAlwaysOn(context)
                        } else {
                            KeepSyncForegroundService.stop(context)
                        }
                    },
                    onRequestBatteryExemption = {
                        BackgroundReliabilityHelper.requestIgnoreBatteryOptimizations(context)
                    },
                    onOpenAppSettings = { BackgroundReliabilityHelper.openAppDetails(context) },
                )
            }

            // 3. Google Keep Account Card
            item {
                AccountCard(
                    uiState = uiState,
                    emailInput = emailInput,
                    onEmailChange = { emailInput = it },
                    masterTokenInput = masterTokenInput,
                    onMasterTokenChange = { masterTokenInput = it },
                    showAdvancedToken = showAdvancedToken,
                    onToggleAdvanced = { showAdvancedToken = !showAdvancedToken },
                    onStartWebSignIn = {
                        val intent = Intent(context, GoogleSignInActivity::class.java).apply {
                            putExtra(GoogleSignInActivity.EXTRA_EMAIL, emailInput.trim())
                        }
                        webSignInLauncher.launch(intent)
                    },
                    onManualTokenSignIn = {
                        scope.launch {
                            val res = repository.signInWithMasterToken(emailInput, masterTokenInput)
                            if (res.isSuccess) {
                                masterTokenInput = ""
                            }
                        }
                    },
                    onSyncNow = triggerManualSync,
                    onSignOut = { scope.launch { repository.signOut() } },
                )
            }

            if (uiState.signedIn) {
                // 3. Watch Settings Card
                item {
                    WatchSettingsCard(
                        showChecked = uiState.preferences.showCheckedOnWatch,
                        placement = uiState.preferences.newItemPlacement,
                        syncIntervalSeconds = uiState.preferences.syncIntervalSeconds,
                        onShowCheckedChange = { repository.setShowCheckedOnWatch(it) },
                        onPlacementChange = { repository.setNewItemPlacement(it) },
                        onSyncIntervalChange = { sec ->
                            repository.setSyncIntervalSeconds(sec)
                            scope.launch {
                                dispatcher.sendStatus(PebbleProtocol.STATUS_OK)
                            }
                        },
                    )
                }

                // 4. Checklist Directory (Default + Multi-list Picker)
                item {
                    Text(
                        text = "Your Google Keep Lists",
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.padding(top = 4.dp),
                    )
                    Text(
                        text = "Tap the star for your instant-launch default list. Checklists selected below appear in the watch list picker.",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }

                if (uiState.checklists.isEmpty()) {
                    item {
                        Card(modifier = Modifier.fillMaxWidth()) {
                            Text(
                                text = if (uiState.syncing) "Syncing your Google Keep lists..." else "No checklists found in Google Keep.",
                                modifier = Modifier.padding(16.dp),
                            )
                        }
                    }
                } else {
                    items(uiState.checklists, key = { it.id }) { checklist ->
                        val allIds = uiState.checklists.map { it.id }
                        val enabledOnWatch = uiState.preferences.enabledListIds.isEmpty() ||
                            checklist.id in uiState.preferences.enabledListIds
                        val isDefault = activeChecklist?.id == checklist.id

                        ChecklistRowCard(
                            checklist = checklist,
                            isDefault = isDefault,
                            enabledOnWatch = enabledOnWatch,
                            onSetDefault = { repository.setDefaultList(checklist.id) },
                            onToggleEnabled = { repository.toggleListEnabledOnWatch(checklist.id, allIds) },
                        )
                    }
                }

                // 5. Interactive Preview of Default List
                if (activeChecklist != null) {
                    item {
                        ActiveListPreviewCard(
                            checklist = activeChecklist,
                            newItemText = newItemText,
                            onNewItemTextChange = { newItemText = it },
                            onAddItem = {
                                val text = newItemText.trim()
                                if (text.isNotEmpty()) {
                                    newItemText = ""
                                    scope.launch {
                                        repository.addItemById(activeChecklist.id, text)
                                    }
                                }
                            },
                            onToggleItem = { itemId, checked ->
                                scope.launch {
                                    repository.toggleItemById(activeChecklist.id, itemId, checked)
                                }
                            },
                        )
                    }
                }
            }

            // Bottom Easter egg option
            item {
                KittyIntrusionCard(
                    kittyChanceBps = uiState.preferences.kittyChanceBps,
                    onKittyChanceBpsChange = { bps ->
                        repository.setKittyChanceBps(bps)
                        scope.launch {
                            dispatcher.sendStatus(PebbleProtocol.STATUS_OK)
                        }
                    },
                )
            }

            item { Spacer(Modifier.height(24.dp)) }
        }
    }
}

@Composable
private fun WatchConnectionCard(
    watches: List<ConnectedWatch>,
    bridgeEnabled: Boolean,
    bridgeUrl: String,
    bridgeWatchName: String?,
    bridgeError: String?,
    statusNote: String?,
    canPush: Boolean,
    onBridgeUrlChange: (String) -> Unit,
    onToggleBridge: (Boolean) -> Unit,
    onLaunchWatch: () -> Unit,
    onPushToWatch: () -> Unit,
) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = Color.White),
    ) {
        Column(modifier = Modifier.padding(16.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Default.Watch, contentDescription = null, tint = PebbleNavy)
                Spacer(Modifier.width(8.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text("Pebble Watch", fontWeight = FontWeight.Bold)
                    val subtitle = when {
                        bridgeWatchName != null -> bridgeWatchName
                        bridgeEnabled -> bridgeError ?: "Connecting to emulator bridge..."
                        watches.isEmpty() -> "No watch connected via Pebble app"
                        else -> watches.joinToString { "${it.name} (${it.platform})" }
                    }
                    Text(subtitle, style = MaterialTheme.typography.bodySmall)
                }
            }

            if (!statusNote.isNullOrBlank()) {
                Spacer(Modifier.height(6.dp))
                Text(
                    text = statusNote,
                    style = MaterialTheme.typography.bodySmall,
                    color = PebbleNavy,
                )
            }

            Spacer(Modifier.height(12.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(
                    onClick = onLaunchWatch,
                    colors = ButtonDefaults.buttonColors(containerColor = PebbleNavy),
                ) {
                    Text("Open on Watch")
                }
                OutlinedButton(
                    onClick = onPushToWatch,
                    enabled = canPush,
                ) {
                    Text("Push Lists")
                }
            }

            HorizontalDivider(modifier = Modifier.padding(vertical = 12.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text("Pebble Emulator Bridge (Dev)", fontWeight = FontWeight.Medium)
                    Text(
                        "Connect directly to Docker emery emulator",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Switch(checked = bridgeEnabled, onCheckedChange = onToggleBridge)
            }
            if (bridgeEnabled) {
                Spacer(Modifier.height(8.dp))
                OutlinedTextField(
                    value = bridgeUrl,
                    onValueChange = onBridgeUrlChange,
                    label = { Text("Bridge URL") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        }
    }
}

@Composable
private fun BackgroundReliabilityCard(
    batteryUnrestricted: Boolean,
    keepAliveEnabled: Boolean,
    onToggleKeepAlive: (Boolean) -> Unit,
    onRequestBatteryExemption: () -> Unit,
    onOpenAppSettings: () -> Unit,
) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = Color.White),
    ) {
        Column(modifier = Modifier.padding(16.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Default.Settings, contentDescription = null, tint = PebbleNavy)
                Spacer(Modifier.width(8.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text("Background Sync", fontWeight = FontWeight.Bold)
                    Text(
                        text = if (batteryUnrestricted) {
                            "Battery optimization disabled (Ready)"
                        } else {
                            "Battery restricted — Android may delay watch syncs"
                        },
                        style = MaterialTheme.typography.bodySmall,
                        color = if (batteryUnrestricted) Color(0xFF1B8238) else MaterialTheme.colorScheme.error,
                    )
                }
            }

            Spacer(Modifier.height(6.dp))
            Text(
                "Refreshes Keep about once an hour in the background (battery-friendly) and syncs live while open on your watch.",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )

            Spacer(Modifier.height(10.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text("Keep Background Service Ready", fontWeight = FontWeight.Medium)
                    Text(
                        "Optional silent notification if Android blocks watch wakeups (does not poll in background)",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Switch(checked = keepAliveEnabled, onCheckedChange = onToggleKeepAlive)
            }

            Spacer(Modifier.height(10.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                if (!batteryUnrestricted) {
                    Button(
                        onClick = onRequestBatteryExemption,
                        colors = ButtonDefaults.buttonColors(containerColor = PebbleNavy),
                        modifier = Modifier.weight(1f),
                    ) {
                        Text("Disable Battery Optimization")
                    }
                }
                OutlinedButton(
                    onClick = onOpenAppSettings,
                    modifier = if (batteryUnrestricted) Modifier.fillMaxWidth() else Modifier.weight(1f),
                ) {
                    Text("App Battery Settings")
                }
            }
        }
    }
}

@Composable
private fun AccountCard(
    uiState: KeepUiState,
    emailInput: String,
    onEmailChange: (String) -> Unit,
    masterTokenInput: String,
    onMasterTokenChange: (String) -> Unit,
    showAdvancedToken: Boolean,
    onToggleAdvanced: () -> Unit,
    onStartWebSignIn: () -> Unit,
    onManualTokenSignIn: () -> Unit,
    onSyncNow: () -> Unit,
    onSignOut: () -> Unit,
) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = Color.White),
    ) {
        Column(modifier = Modifier.padding(16.dp)) {
            Text("Google Keep Account", fontWeight = FontWeight.Bold)
            Spacer(Modifier.height(6.dp))

            if (uiState.signedIn) {
                Text(uiState.email ?: "Signed in", style = MaterialTheme.typography.bodyMedium)
                if (uiState.preferences.lastSyncEpochMs > 0L) {
                    val formatted = remember(uiState.preferences.lastSyncEpochMs) {
                        DateFormat.getTimeInstance(DateFormat.MEDIUM)
                            .format(Date(uiState.preferences.lastSyncEpochMs))
                    }
                    Text(
                        "Last synced at $formatted",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Spacer(Modifier.height(10.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = onSyncNow, enabled = !uiState.syncing) {
                        Text(if (uiState.syncing) "Syncing..." else "Sync Now")
                    }
                    OutlinedButton(onClick = onSignOut) {
                        Text("Sign Out")
                    }
                }
            } else {
                Text(
                    "Connect directly to Google Keep from your phone (no external server). Enter your Google email, then sign in.",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Spacer(Modifier.height(10.dp))
                OutlinedTextField(
                    value = emailInput,
                    onValueChange = onEmailChange,
                    label = { Text("Google email") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
                Spacer(Modifier.height(10.dp))
                Button(
                    onClick = onStartWebSignIn,
                    enabled = emailInput.contains("@") && !uiState.syncing,
                    modifier = Modifier.fillMaxWidth(),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = KeepYellow,
                        contentColor = Color.Black,
                    ),
                ) {
                    Text("Sign in with Google", fontWeight = FontWeight.Bold)
                }

                TextButton(onClick = onToggleAdvanced) {
                    Text(if (showAdvancedToken) "Hide manual Master Token" else "Advanced: Paste Master Token (aas_et/...)")
                }

                if (showAdvancedToken) {
                    OutlinedTextField(
                        value = masterTokenInput,
                        onValueChange = onMasterTokenChange,
                        label = { Text("Master Token (aas_et/...)") },
                        singleLine = true,
                        visualTransformation = PasswordVisualTransformation(),
                        keyboardOptions = KeyboardOptions(
                            autoCorrectEnabled = false,
                            keyboardType = KeyboardType.Password,
                        ),
                        modifier = Modifier.fillMaxWidth(),
                    )
                    Spacer(Modifier.height(8.dp))
                    OutlinedButton(
                        onClick = onManualTokenSignIn,
                        enabled = emailInput.contains("@") && masterTokenInput.isNotBlank() && !uiState.syncing,
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        Text("Connect with Master Token")
                    }
                }
            }

            if (!uiState.lastError.isNullOrBlank()) {
                Spacer(Modifier.height(8.dp))
                Text(
                    text = uiState.lastError,
                    color = MaterialTheme.colorScheme.error,
                    style = MaterialTheme.typography.bodySmall,
                )
            }
        }
    }
}

@Composable
private fun WatchSettingsCard(
    showChecked: Boolean,
    placement: NewItemPlacement,
    syncIntervalSeconds: Int,
    onShowCheckedChange: (Boolean) -> Unit,
    onPlacementChange: (NewItemPlacement) -> Unit,
    onSyncIntervalChange: (Int) -> Unit,
) {
    val syncOptions = remember {
        listOf(
            15 to "15s",
            30 to "30s",
            60 to "60s",
            0 to "Off",
        )
    }

    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = Color.White),
    ) {
        Column(modifier = Modifier.padding(16.dp)) {
            Text("Watch Behavior", fontWeight = FontWeight.Bold)
            Spacer(Modifier.height(8.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text("Show checked items")
                    Text(
                        "Display completed items in a Checked section on watch",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Switch(checked = showChecked, onCheckedChange = onShowCheckedChange)
            }
            HorizontalDivider(modifier = Modifier.padding(vertical = 8.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text("Voice-added items go to top")
                    Text(
                        if (placement == NewItemPlacement.TOP) "New items appear first" else "New items append at bottom",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Switch(
                    checked = placement == NewItemPlacement.TOP,
                    onCheckedChange = { top ->
                        onPlacementChange(if (top) NewItemPlacement.TOP else NewItemPlacement.BOTTOM)
                    },
                )
            }
            HorizontalDivider(modifier = Modifier.padding(vertical = 8.dp))
            Text("Watch sync frequency", fontWeight = FontWeight.Medium)
            Text(
                "Only runs while Keepebble is open on your watch",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Spacer(Modifier.height(8.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                syncOptions.forEach { (sec, label) ->
                    FilterChip(
                        selected = syncIntervalSeconds == sec,
                        onClick = { onSyncIntervalChange(sec) },
                        label = { Text(label) },
                        colors = FilterChipDefaults.filterChipColors(
                            selectedContainerColor = KeepYellow,
                            selectedLabelColor = Color.Black,
                        ),
                        modifier = Modifier.weight(1f),
                    )
                }
            }
        }
    }
}

@Composable
private fun ChecklistRowCard(
    checklist: KeepChecklist,
    isDefault: Boolean,
    enabledOnWatch: Boolean,
    onSetDefault: () -> Unit,
    onToggleEnabled: () -> Unit,
) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = Color.White),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Checkbox(checked = enabledOnWatch, onCheckedChange = { onToggleEnabled() })
            Box(
                modifier = Modifier
                    .size(12.dp)
                    .clip(CircleShape)
                    .background(keepColorToCompose(checklist.color)),
            )
            Spacer(Modifier.width(10.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(checklist.displayTitle, fontWeight = FontWeight.SemiBold)
                Text(
                    "${checklist.uncheckedItems.size} remaining · ${checklist.checkedItems.size} checked",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            IconButton(onClick = onSetDefault) {
                Icon(
                    imageVector = if (isDefault) Icons.Default.Star else Icons.Default.StarBorder,
                    contentDescription = "Set default watch list",
                    tint = if (isDefault) KeepYellow else Color.Gray,
                )
            }
        }
    }
}

@Composable
private fun ActiveListPreviewCard(
    checklist: KeepChecklist,
    newItemText: String,
    onNewItemTextChange: (String) -> Unit,
    onAddItem: () -> Unit,
    onToggleItem: (String, Boolean) -> Unit,
) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = Color.White),
    ) {
        Column(modifier = Modifier.padding(16.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(
                    modifier = Modifier
                        .size(14.dp)
                        .clip(RoundedCornerShape(4.dp))
                        .background(keepColorToCompose(checklist.color)),
                )
                Spacer(Modifier.width(8.dp))
                Text(
                    "Preview: ${checklist.displayTitle}",
                    fontWeight = FontWeight.Bold,
                    style = MaterialTheme.typography.titleMedium,
                )
            }
            Spacer(Modifier.height(10.dp))

            Row(verticalAlignment = Alignment.CenterVertically) {
                OutlinedTextField(
                    value = newItemText,
                    onValueChange = onNewItemTextChange,
                    label = { Text("Quick add item") },
                    singleLine = true,
                    modifier = Modifier.weight(1f),
                )
                Spacer(Modifier.width(8.dp))
                IconButton(onClick = onAddItem) {
                    Icon(Icons.Default.Add, contentDescription = "Add item")
                }
            }
            Spacer(Modifier.height(8.dp))

            val ordered = checklist.orderedForWatch(includeChecked = true)
            if (ordered.isEmpty()) {
                Text("List is empty.", style = MaterialTheme.typography.bodySmall)
            } else {
                ordered.take(20).forEach { item ->
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable { onToggleItem(item.id, !item.checked) }
                            .padding(vertical = 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Icon(
                            imageVector = if (item.checked) Icons.Default.CheckCircle else Icons.Default.RadioButtonUnchecked,
                            contentDescription = null,
                            tint = if (item.checked) Color(0xFF1B8238) else Color.Gray,
                            modifier = Modifier.size(20.dp),
                        )
                        Spacer(Modifier.width(10.dp))
                        Text(
                            text = item.text,
                            textDecoration = if (item.checked) TextDecoration.LineThrough else TextDecoration.None,
                            color = if (item.checked) Color.Gray else Color.Black,
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun KittyIntrusionCard(
    kittyChanceBps: Int,
    onKittyChanceBpsChange: (Int) -> Unit,
) {
    fun formatPercent(bps: Int): String = when {
        bps <= 0 -> "0"
        bps % 100 == 0 -> (bps / 100).toString()
        bps % 10 == 0 -> String.format(Locale.US, "%.1f", bps / 100.0)
        else -> String.format(Locale.US, "%.2f", bps / 100.0)
    }

    var textValue by remember { mutableStateOf(formatPercent(kittyChanceBps)) }
    val parsedTextBps = textValue.toDoubleOrNull()?.let {
        (it.coerceIn(0.0, 100.0) * 100.0).roundToInt().coerceIn(0, 10000)
    }
    if (parsedTextBps != null && parsedTextBps != kittyChanceBps && textValue.isNotEmpty()) {
        // Keep textValue synchronized when initialized or changed externally
    }

    val subtitle = if (kittyChanceBps <= 0) {
        "Off (0%)"
    } else {
        "${formatPercent(kittyChanceBps)}% chance when marking items off"
    }

    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = Color.White),
    ) {
        Column(modifier = Modifier.padding(16.dp)) {
            Text("Kitty Intrusion", fontWeight = FontWeight.Bold)
            Spacer(Modifier.height(4.dp))
            Text(
                text = subtitle,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Spacer(Modifier.height(8.dp))
            OutlinedTextField(
                value = textValue,
                onValueChange = { raw ->
                    val filtered = buildString {
                        var seenDot = false
                        for (ch in raw) {
                            if (ch.isDigit()) {
                                append(ch)
                            } else if (ch == '.' && !seenDot) {
                                seenDot = true
                                append(ch)
                            }
                        }
                    }
                    textValue = filtered
                    val pct = filtered.toDoubleOrNull()
                    if (pct != null) {
                        val clamped = pct.coerceIn(0.0, 100.0)
                        if (pct > 100.0) {
                            textValue = "100"
                        }
                        val newBps = (clamped * 100.0).roundToInt().coerceIn(0, 10000)
                        if (newBps != kittyChanceBps) {
                            onKittyChanceBpsChange(newBps)
                        }
                    } else if (filtered.isEmpty()) {
                        if (kittyChanceBps != 0) {
                            onKittyChanceBpsChange(0)
                        }
                    }
                },
                label = { Text("Chance (0 – 100%)") },
                suffix = { Text("%") },
                singleLine = true,
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal),
                modifier = Modifier.fillMaxWidth(),
            )
        }
    }
}

private fun keepColorToCompose(color: KeepColor): Color = when (color) {
    KeepColor.RED -> Color(0xFFE57B73)
    KeepColor.ORANGE -> Color(0xFFEDAA1C)
    KeepColor.YELLOW -> Color(0xFFF2DF52)
    KeepColor.GREEN -> Color(0xFFB2E673)
    KeepColor.TEAL -> Color(0xFF85E8D4)
    KeepColor.BLUE -> Color(0xFFA6DCF0)
    KeepColor.CERULEAN -> Color(0xFF93B8F2)
    KeepColor.PURPLE -> Color(0xFFC698F2)
    KeepColor.PINK -> Color(0xFFF2B3D6)
    KeepColor.BROWN -> Color(0xFFD6B591)
    KeepColor.GRAY -> Color(0xFFD3D7DC)
    KeepColor.DEFAULT -> KeepYellow
}
