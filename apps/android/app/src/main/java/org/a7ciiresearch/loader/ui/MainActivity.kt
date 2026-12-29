package org.a7ciiresearch.loader.ui

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.documentfile.provider.DocumentFile
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.a7ciiresearch.loader.model.ModuleToggle
import org.a7ciiresearch.loader.model.PinManifest
import org.a7ciiresearch.loader.model.SuiteMode
import org.a7ciiresearch.loader.model.SuitePlan
import org.a7ciiresearch.loader.model.TvFamily
import org.a7ciiresearch.loader.usb.CameraUsbMode
import org.a7ciiresearch.loader.usb.MscBulkTransport
import org.a7ciiresearch.loader.usb.SenserAuthClient
import org.a7ciiresearch.loader.usb.SenserKeyProvider
import org.a7ciiresearch.loader.usb.SenserServiceClient
import org.a7ciiresearch.loader.usb.SonyUsbConstants
import org.a7ciiresearch.loader.usb.SonyUsbDiscovery
import org.a7ciiresearch.loader.usb.SonyUsbSessionHandle
import org.a7ciiresearch.loader.usb.UsbCameraInfo
import java.io.IOException
import java.util.ServiceLoader

private val CinemaBg = Color(0xFF0E1116)
private val CinemaSurface = Color(0xFF161B22)
private val CinemaBorder = Color(0xFF2B3442)
private val CinemaText = Color(0xFFE6EDF3)
private val CinemaMuted = Color(0xFF9AA4B2)
private val CinemaAmber = Color(0xFFF59E0B)
private val CinemaGreen = Color(0xFF22C55E)
private val CinemaSky = Color(0xFF38BDF8)
private val CinemaRed = Color(0xFFEF4444)

private val CinemaDarkColors = darkColorScheme(
    primary = CinemaAmber,
    onPrimary = Color(0xFF0B0F14),
    background = CinemaBg,
    onBackground = CinemaText,
    surface = CinemaSurface,
    onSurface = CinemaText,
    error = CinemaRed,
)

class MainActivity : ComponentActivity() {

    private lateinit var usbManager: UsbManager

    private var cameraInfo by mutableStateOf(UsbCameraInfo(null, CameraUsbMode.DISCONNECTED, false))
    private var plan by mutableStateOf(SuitePlan(mode = SuiteMode.OG_MULTI, labFf60p2f = true, wakeHeal = true))
    private var packTreeUri by mutableStateOf<Uri?>(null)
    private var packSummary by mutableStateOf("No local module folder selected (tap Select Module Pack)")
    private var manifest by mutableStateOf<PinManifest?>(null)
    private var isBusy by mutableStateOf(false)
    private var progressFraction by mutableFloatStateOf(0f)
    private var progressStatus by mutableStateOf("Ready — plug USB-C OTG cable to a7C II.")
    private val logs = mutableStateListOf<String>()
    private val discoveredKeyProvider: SenserKeyProvider? by lazy {
        runCatching { ServiceLoader.load(SenserKeyProvider::class.java).firstOrNull() }.getOrNull()
    }

    private fun activeKeyProvider(): SenserKeyProvider? = registeredKeyProvider ?: discoveredKeyProvider

    private val openPackLauncher = registerForActivityResult(
        ActivityResultContracts.OpenDocumentTree()
    ) { uri ->
        if (uri != null) {
            runCatching {
                contentResolver.takePersistableUriPermission(
                    uri,
                    Intent.FLAG_GRANT_READ_URI_PERMISSION,
                )
            }
            packTreeUri = uri
            inspectSelectedPack(uri)
        }
    }

    private val usbReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            when (intent.action) {
                UsbManager.ACTION_USB_DEVICE_ATTACHED,
                UsbManager.ACTION_USB_DEVICE_DETACHED,
                ACTION_USB_PERMISSION,
                -> refreshUsbState()
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        usbManager = getSystemService(Context.USB_SERVICE) as UsbManager

        val filter = IntentFilter().apply {
            addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED)
            addAction(UsbManager.ACTION_USB_DEVICE_DETACHED)
            addAction(ACTION_USB_PERMISSION)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            registerReceiver(usbReceiver, filter, RECEIVER_NOT_EXPORTED)
        } else {
            @Suppress("DEPRECATION")
            registerReceiver(usbReceiver, filter)
        }

        refreshUsbState()
        appendLog("a7C II (Ver. 2.01) Android USB-C OTG Loader initialized.")
        appendLog("Zero Sony binaries bundled. Select your locally built helper_c2/ folder via SAF.")

        setContent {
            MaterialTheme(colorScheme = CinemaDarkColors) {
                Surface(modifier = Modifier.fillMaxSize(), color = CinemaBg) {
                    LoaderScreen(
                        cameraInfo = cameraInfo,
                        plan = plan,
                        packSummary = packSummary,
                        isBusy = isBusy,
                        progressFraction = progressFraction,
                        progressStatus = progressStatus,
                        logs = logs,
                        onRefreshUsb = ::refreshUsbState,
                        onRequestUsbPermission = ::requestUsbPermission,
                        onSelectPackFolder = { openPackLauncher.launch(null) },
                        onUpdatePlan = { updated -> plan = updated },
                        onVerifyPackOffline = ::verifyLocalPackOffline,
                        onProbeCameraUsb = ::probeConnectedCamera,
                        onApplyCameraUsb = ::applySuiteOverUsb,
                    )
                }
            }
        }
    }

    override fun onDestroy() {
        runCatching { unregisterReceiver(usbReceiver) }
        super.onDestroy()
    }

    private fun appendLog(line: String) {
        logs.add(line)
        if (logs.size > 250) {
            logs.removeAt(0)
        }
    }

    private fun refreshUsbState() {
        cameraInfo = SonyUsbDiscovery.scan(usbManager)
        when (cameraInfo.mode) {
            CameraUsbMode.MASS_STORAGE ->
                appendLog("USB: Sony a7C II Mass Storage (${cameraInfo.vidPid}), permission=${cameraInfo.hasPermission}")
            CameraUsbMode.SERVICE_MODE ->
                appendLog("USB: Sony Service Mode (${cameraInfo.vidPid}), permission=${cameraInfo.hasPermission}")
            CameraUsbMode.STUCK_SERVICE ->
                appendLog("USB: Stuck Service Mode (${cameraInfo.vidPid}) — unplug USB, power OFF, pull NP-FZ100 battery 10-15s.")
            CameraUsbMode.OTHER_SONY ->
                appendLog("USB: Other Sony device (${cameraInfo.vidPid}) — set USB Connection Mode = Mass Storage.")
            CameraUsbMode.DISCONNECTED -> Unit
        }
    }

    private fun requestUsbPermission() {
        val dev = cameraInfo.device ?: return
        val permIntent = Intent(ACTION_USB_PERMISSION).setPackage(packageName)
        val flags = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            PendingIntent.FLAG_MUTABLE
        } else {
            0
        }
        val pi = PendingIntent.getBroadcast(this, 0, permIntent, flags)
        usbManager.requestPermission(dev, pi)
    }

    private fun inspectSelectedPack(treeUri: Uri) {
        lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    val root = DocumentFile.fromTreeUri(this@MainActivity, treeUri)
                        ?: return@runCatching null to "Unable to open selected folder."
                    val pinsFile = root.findFile("pins.json")
                        ?: return@runCatching null to "Folder selected, but pins.json not found."
                    val text = contentResolver.openInputStream(pinsFile.uri)
                        ?.bufferedReader()
                        ?.use { it.readText() }
                        ?: return@runCatching null to "Could not read pins.json."
                    val parsed = PinManifest.parse(text)
                    val soCount = root.listFiles().count { it.name?.endsWith(".so") == true }
                    parsed to "Loaded pins.json (${parsed.pins.size} SHA-256 pins, $soCount local .so files)"
                }.getOrElse { exc ->
                    null to "Invalid pins.json: ${exc.message ?: exc.javaClass.simpleName}"
                }
            }
            manifest = result.first
            packSummary = result.second
            val prefix = if (result.first != null) "PASS  SAF Pack:" else "FAIL  SAF Pack:"
            appendLog("$prefix ${result.second}")
        }
    }

    private fun verifyLocalPackOffline() {
        val errors = plan.validate()
        if (errors.isNotEmpty()) {
            appendLog("FAIL Validation: ${errors.joinToString("; ")}")
            return
        }
        val treeUri = packTreeUri
        val activeManifest = manifest
        if (treeUri == null || activeManifest == null) {
            appendLog("Select your local helper_c2/ folder (containing .so modules + pins.json) first.")
            return
        }

        isBusy = true
        progressFraction = 0f
        val steps = plan.buildSteps()
        progressStatus = "Verifying ${steps.size} local modules (SHA-256)..."
        appendLog("=== Offline SHA-256 Verification (${plan.mode.cliValue}, ${plan.effectiveFamily().name}, ${steps.size} steps) ===")

        lifecycleScope.launch {
            var passed = 0
            try {
                withContext(Dispatchers.IO) {
                    val root = DocumentFile.fromTreeUri(this@MainActivity, treeUri)
                        ?: error("Cannot access SAF folder.")
                    for ((idx, step) in steps.withIndex()) {
                        val expected = activeManifest.expectedSha256(step)
                            ?: error("Missing pin in pins.json for ${step.pinKey}")
                        val doc = root.findFile(step.fileName)
                            ?: error("Missing file: ${step.fileName}")
                        val bytes = contentResolver.openInputStream(doc.uri)?.use { it.readBytes() }
                            ?: error("Cannot read ${step.fileName}")
                        val actual = PinManifest.sha256Hex(bytes)
                        if (!actual.equals(expected, ignoreCase = true)) {
                            error("SHA-256 mismatch for ${step.fileName} (expected ${expected.take(12)}, got ${actual.take(12)})")
                        }
                        passed++
                        val frac = passed.toFloat() / steps.size.toFloat()
                        withContext(Dispatchers.Main) {
                            progressFraction = frac
                            progressStatus = "Verified $passed / ${steps.size}: ${step.design}"
                            appendLog("PASS  [${idx + 1}/${steps.size}] ${step.fileName} (${bytes.size} B, SHA-256 OK)")
                        }
                    }
                }
                progressStatus = "ALL $passed / ${steps.size} modules passed SHA-256 verification (zero USB touched)."
                appendLog(progressStatus)
            } catch (e: Exception) {
                progressStatus = "Verification failed: ${e.message}"
                appendLog("FAIL  ${e.message}")
            } finally {
                isBusy = false
            }
        }
    }

    private fun probeConnectedCamera() {
        val info = cameraInfo
        val dev = info.device
        if (dev == null) {
            appendLog("No Sony USB device connected. Connect a7C II with a USB-C OTG data cable.")
            return
        }
        if (!info.hasPermission) {
            appendLog("Requesting Android USB Host permission for ${info.vidPid}...")
            requestUsbPermission()
            return
        }

        isBusy = true
        progressStatus = "Probing ${info.vidPid} over USB-C OTG..."
        lifecycleScope.launch {
            try {
                val msg = withContext(Dispatchers.IO) {
                    SonyUsbSessionHandle.open(usbManager, dev).use { handle ->
                        when (info.mode) {
                            CameraUsbMode.MASS_STORAGE -> {
                                val msc = MscBulkTransport(handle)
                                msc.testUnitReady()
                                val inq = msc.inquiry()
                                "MSC OK: vendor='${inq.vendor}', product='${inq.product}', sonyCamera=${inq.isSonyCamera}. " +
                                    "Ready for START_SENSER + SenserKeyProvider session (see apps/android/README.md)."
                            }
                            CameraUsbMode.SERVICE_MODE ->
                                "Service Mode (${info.vidPid}) claimed cleanly over Bulk EP0. " +
                                    "Ready for SenserServiceClient.runOneSession()."
                            CameraUsbMode.STUCK_SERVICE ->
                                "Stuck Service Mode (${info.vidPid}). Unplug USB, power OFF, pull NP-FZ100 battery 10-15s, then boot in STILLS + Mass Storage."
                            else ->
                                "Claimed ${info.vidPid}, but device is not in Mass Storage (054C:0E8A) or Service Mode (054C:0336)."
                        }
                    }
                }
                progressStatus = "USB-C OTG handshake probe succeeded."
                appendLog("PASS  $msg")
            } catch (e: Exception) {
                progressStatus = "USB probe error: ${e.message}"
                appendLog("FAIL  USB probe error: ${e.message}")
            } finally {
                isBusy = false
            }
        }
    }

    private fun applySuiteOverUsb() {
        val errors = plan.validate()
        if (errors.isNotEmpty()) {
            val msg = "Validation failed: ${errors.joinToString("; ")}"
            progressStatus = msg
            appendLog("FAIL  $msg")
            return
        }
        val treeUri = packTreeUri
        val activeManifest = manifest
        if (treeUri == null || activeManifest == null) {
            val msg = "Select your local helper_c2/ folder (with pins.json + .so files) via SAF before applying."
            progressStatus = msg
            appendLog("FAIL  $msg")
            return
        }
        val provider = activeKeyProvider()
        if (provider == null) {
            val msg = "No SenserKeyProvider configured. Supply your local offline SenserKeyProvider " +
                "(via META-INF/services or MainActivity.registeredKeyProvider; see apps/android/README.md). " +
                "Zero Sony keys are bundled in this APK."
            progressStatus = "Missing local SenserKeyProvider (see log)."
            appendLog("FAIL  $msg")
            return
        }

        val info = SonyUsbDiscovery.scan(usbManager)
        cameraInfo = info
        val dev = info.device
        if (dev == null) {
            val msg = "No Sony USB device connected. Cold-boot camera in STILLS + Mass Storage and connect USB-C OTG."
            progressStatus = msg
            appendLog("FAIL  $msg")
            return
        }
        if (!info.hasPermission) {
            progressStatus = "Grant Android USB permission for ${info.vidPid}, then tap Apply USB again."
            appendLog("Requesting Android USB Host permission for ${info.vidPid}...")
            requestUsbPermission()
            return
        }
        if (info.mode != CameraUsbMode.MASS_STORAGE && info.mode != CameraUsbMode.SERVICE_MODE) {
            val msg = if (info.mode == CameraUsbMode.STUCK_SERVICE) {
                "Camera stuck in Sony Service PID ${info.vidPid}. Unplug USB, power OFF, pull NP-FZ100 battery 10-15s, then reconnect in STILLS + Mass Storage."
            } else {
                "Unsupported Sony USB device ${info.vidPid}. Switch camera USB Connection Mode to Mass Storage."
            }
            progressStatus = msg
            appendLog("FAIL  $msg")
            return
        }

        val steps = plan.buildSteps()
        isBusy = true
        progressFraction = 0f
        progressStatus = "Pre-verifying ${steps.size} local .so modules before opening USB..."
        appendLog("=== Live USB-C OTG One-Session Apply (${plan.mode.cliValue}, ${plan.effectiveFamily().name}, ${steps.size} steps) ===")

        lifecycleScope.launch {
            try {
                val appliedSteps = withContext(Dispatchers.IO) {
                    // 1. Pre-load & SHA-256 verify EVERY module from SAF before touching USB
                    val root = DocumentFile.fromTreeUri(this@MainActivity, treeUri)
                        ?: throw IOException("Cannot access SAF folder.")
                    val preloaded = LinkedHashMap<String, ByteArray>(steps.size)
                    for (step in steps) {
                        val expectedSha = activeManifest.expectedSha256(step)
                            ?: throw IOException("Missing SHA-256 pin in pins.json for ${step.pinKey}")
                        val doc = root.findFile(step.fileName)
                            ?: throw IOException("Missing local module file: ${step.fileName}")
                        val bytes = contentResolver.openInputStream(doc.uri)?.use { it.readBytes() }
                            ?: throw IOException("Cannot read ${step.fileName}")
                        if (bytes.isEmpty() || bytes.size > SonyUsbConstants.MAX_LIBRARY_BYTES) {
                            throw IOException(
                                "${step.fileName} size (${bytes.size} B) outside 1..${SonyUsbConstants.MAX_LIBRARY_BYTES} B."
                            )
                        }
                        val actualSha = PinManifest.sha256Hex(bytes)
                        if (!actualSha.equals(expectedSha, ignoreCase = true)) {
                            throw IOException(
                                "SHA-256 mismatch for ${step.fileName} (expected ${expectedSha.take(12)}, got ${actualSha.take(12)})."
                            )
                        }
                        preloaded[step.pinKey] = bytes
                    }
                    runOnUiThread {
                        appendLog("PASS  All ${steps.size} local .so modules verified offline (SHA-256 OK).")
                    }

                    // 2. If in Mass Storage (054C:0E8A), initiate START_SENSER switch and wait for 054C:0336
                    var serviceDevice = if (info.mode == CameraUsbMode.SERVICE_MODE) dev else null
                    if (serviceDevice == null) {
                        runOnUiThread {
                            progressStatus = "Switching ${info.vidPid} from Mass Storage -> Service Mode..."
                            appendLog("Phase 1/2: Opening MSC ${info.vidPid} (SCSI INQUIRY + START_SENSER)...")
                        }
                        SonyUsbSessionHandle.open(usbManager, dev).use { mscHandle ->
                            val msc = MscBulkTransport(mscHandle)
                            msc.testUnitReady()
                            val inq = msc.inquiry()
                            if (!inq.isSonyCamera) {
                                throw IOException("Refused non-Sony MSC device: vendor='${inq.vendor}', product='${inq.product}'.")
                            }
                            val switchAuth = SenserAuthClient(mscHandle, provider)
                            switchAuth.startSenser()
                            // Camera drops off USB mid-exchange while re-enumerating to 054C:0336
                            runCatching { switchAuth.authenticate() }
                        }

                        runOnUiThread {
                            progressStatus = "Waiting for Sony Service Mode (054C:0336)... Confirm Mass Storage prompt on camera LCD if shown."
                            appendLog("Waiting up to ${SERVICE_ENUM_WAIT_MS / 1000}s for 054C:0336 Service Mode enumeration...")
                        }
                        val deadline = System.currentTimeMillis() + SERVICE_ENUM_WAIT_MS
                        var permissionRequested = false
                        while (System.currentTimeMillis() < deadline) {
                            val scanned = SonyUsbDiscovery.scan(usbManager)
                            if (scanned.mode == CameraUsbMode.SERVICE_MODE && scanned.device != null) {
                                if (scanned.hasPermission) {
                                    serviceDevice = scanned.device
                                    break
                                } else if (!permissionRequested) {
                                    permissionRequested = true
                                    runOnUiThread {
                                        cameraInfo = scanned
                                        appendLog("Requesting USB Host permission for Service Mode ${scanned.vidPid}...")
                                        requestUsbPermission()
                                    }
                                }
                            }
                            delay(SERVICE_ENUM_POLL_MS)
                        }
                        if (serviceDevice == null) {
                            throw IOException(
                                "Timed out waiting for Sony Service Mode (054C:0336) with USB permission. " +
                                    "Approve the Android USB prompt if shown, then tap Apply USB again."
                            )
                        }
                    }

                    // 3. Service Mode auth + full one-session Jiritsu apply with guaranteed STOP_SENSER teardown
                    val targetServiceDev = serviceDevice
                        ?: throw IOException("Service Mode USB device unavailable.")
                    SonyUsbSessionHandle.open(usbManager, targetServiceDev).use { svcHandle ->
                        val auth = SenserAuthClient(svcHandle, provider)
                        try {
                            runOnUiThread {
                                progressStatus = "Authenticating Sony Service Mode (054C:0336)..."
                                appendLog("Phase 3: Authenticating Senser Service Mode session...")
                            }
                            auth.startSenser()
                            auth.authenticate()
                            runOnUiThread {
                                appendLog("PASS  Service Mode authenticated. Running ${steps.size}-step one-session apply...")
                            }

                            val client = SenserServiceClient(svcHandle)
                            client.runOneSession(
                                steps = steps,
                                loadBytes = { step ->
                                    preloaded[step.pinKey]
                                        ?: throw IOException("Preloaded payload missing for ${step.pinKey}")
                                },
                                manifest = activeManifest,
                                onLog = { msg -> runOnUiThread { appendLog(msg) } },
                                onStepProgress = { stepNum, total, design ->
                                    runOnUiThread {
                                        progressFraction = (stepNum - 1).toFloat() / total.coerceAtLeast(1).toFloat()
                                        progressStatus = "Step $stepNum / $total: $design..."
                                    }
                                },
                            )
                        } finally {
                            auth.stopSenser()
                        }
                    }
                }
                if (appliedSteps != steps.size) {
                    throw IOException(
                        "Incomplete USB apply session ($appliedSteps / ${steps.size} steps completed). " +
                            "Cold-boot camera (battery out 10-15s) before recording."
                    )
                }
                progressFraction = 1f
                progressStatus = "ALL $appliedSteps steps applied cleanly in one USB-C OTG session!"
            } catch (e: Exception) {
                progressStatus = "USB apply failed: ${e.message}"
                appendLog("FAIL  ${e.message}")
            } finally {
                isBusy = false
                refreshUsbState()
            }
        }
    }

    companion object {
        private const val ACTION_USB_PERMISSION = "org.a7ciiresearch.loader.USB_PERMISSION"
        private const val SERVICE_ENUM_WAIT_MS = 120_000L
        private const val SERVICE_ENUM_POLL_MS = 500L

        /**
         * Optional hook for local offline builds to register a SenserKeyProvider without
         * embedding any proprietary Sony key constants in this open-source repository.
         */
        @Volatile
        var registeredKeyProvider: SenserKeyProvider? = null
    }
}

@Composable
private fun LoaderScreen(
    cameraInfo: UsbCameraInfo,
    plan: SuitePlan,
    packSummary: String,
    isBusy: Boolean,
    progressFraction: Float,
    progressStatus: String,
    logs: List<String>,
    onRefreshUsb: () -> Unit,
    onRequestUsbPermission: () -> Unit,
    onSelectPackFolder: () -> Unit,
    onUpdatePlan: (SuitePlan) -> Unit,
    onVerifyPackOffline: () -> Unit,
    onProbeCameraUsb: () -> Unit,
    onApplyCameraUsb: () -> Unit,
) {
    val steps = plan.buildSteps()
    val errors = plan.validate()
    val warnings = plan.warnings()
    var showApplyConfirm by remember { mutableStateOf(false) }

    if (showApplyConfirm) {
        val warnBlock = if (warnings.isNotEmpty()) {
            "\n\n" + warnings.joinToString("\n")
        } else {
            ""
        }
        AlertDialog(
            onDismissRequest = { showApplyConfirm = false },
            containerColor = CinemaSurface,
            titleContentColor = CinemaAmber,
            textContentColor = CinemaText,
            title = { Text("Apply ${steps.size} Volatile RAM Steps?") },
            text = {
                Text(
                    "Mode: ${plan.mode.title} (${plan.effectiveFamily().name})\n\n" +
                        "Pre-flight checklist:\n" +
                        "• Camera cold-booted (battery out 10-15s if previously loaded)\n" +
                        "• Mode dial set to STILLS\n" +
                        "• USB Connection Mode = Mass Storage" +
                        warnBlock +
                        "\n\nZero NAND flash is written. Continue?"
                )
            },
            confirmButton = {
                Button(
                    onClick = {
                        showApplyConfirm = false
                        onApplyCameraUsb()
                    },
                    colors = ButtonDefaults.buttonColors(
                        containerColor = CinemaAmber,
                        contentColor = Color(0xFF0B0F14),
                    ),
                ) {
                    Text("Apply Live", fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(onClick = { showApplyConfirm = false }) {
                    Text("Cancel", color = CinemaMuted)
                }
            },
        )
    }

    LazyColumn(
        modifier = Modifier
            .fillMaxSize()
            .padding(14.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        item {
            Column {
                Text(
                    text = "SONY a7C II (Ver. 2.01 · v${SuitePlan.APP_VERSION})",
                    color = CinemaAmber,
                    fontSize = 12.sp,
                    fontWeight = FontWeight.Bold,
                    letterSpacing = 1.sp,
                )
                Text(
                    text = "USB-C OTG Cinema Suite Loader",
                    color = CinemaText,
                    fontSize = 21.sp,
                    fontWeight = FontWeight.Bold,
                )
            }
        }

        // USB-C OTG Status Card
        item {
            val (badgeColor, badgeText) = when (cameraInfo.mode) {
                CameraUsbMode.MASS_STORAGE -> CinemaGreen to "054C:0E8A Mass Storage"
                CameraUsbMode.SERVICE_MODE -> CinemaSky to "054C:0336 Service Mode"
                CameraUsbMode.STUCK_SERVICE -> CinemaRed to "054C:096F Stuck Service — Pull Battery"
                CameraUsbMode.OTHER_SONY -> CinemaAmber to "${cameraInfo.vidPid} Switch to MSC"
                CameraUsbMode.DISCONNECTED -> CinemaMuted to "No Camera Connected"
            }
            CinemaCard(title = "USB-C OTG CAMERA STATUS") {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(text = badgeText, color = badgeColor, fontWeight = FontWeight.Bold, fontSize = 14.sp)
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        if (cameraInfo.device != null && !cameraInfo.hasPermission) {
                            OutlinedButton(onClick = onRequestUsbPermission) {
                                Text("Grant USB", color = CinemaAmber)
                            }
                        }
                        OutlinedButton(onClick = onRefreshUsb) {
                            Text("Scan", color = CinemaText)
                        }
                    }
                }
                Spacer(Modifier.height(6.dp))
                Text(
                    text = "Unrooted USB Host Mode: cold-boot camera -> Mode dial STILLS -> Setup > USB > Mass Storage -> connect USB-C cable.",
                    color = CinemaMuted,
                    fontSize = 12.sp,
                )
            }
        }

        // Battery-Pull Safety Banner
        item {
            CinemaCard(title = "100% VOLATILE RAM-ONLY SAFETY") {
                Text(
                    text = "Zero NAND flash writes, zero brick risk. Removing the NP-FZ100 battery for 10-15 seconds returns executable memory to 100% stock. Zero Sony binaries are bundled in this APK.",
                    color = CinemaText,
                    fontSize = 12.sp,
                )
            }
        }

        // SAF Local Module Pack Card
        item {
            CinemaCard(title = "LOCAL MODULE PACK (SAF)") {
                Text(text = packSummary, color = CinemaMuted, fontSize = 12.sp)
                Spacer(Modifier.height(8.dp))
                OutlinedButton(onClick = onSelectPackFolder, enabled = !isBusy) {
                    Text("Select Local helper_c2/ Folder", color = CinemaAmber)
                }
            }
        }

        // Mode Selector
        item {
            CinemaCard(title = "CAPTURE MODE (${steps.size} STEPS · ${plan.effectiveFamily().name})") {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    SuiteMode.entries.forEach { mode ->
                        val selected = plan.mode == mode
                        FilterChip(
                            selected = selected,
                            onClick = {
                                val nextFamily = if (mode.palOnly) TvFamily.PAL else plan.family
                                onUpdatePlan(
                                    plan.copy(
                                        mode = mode,
                                        family = nextFamily,
                                        si = if (mode == SuiteMode.OG_57K) plan.si else false,
                                        siHevc = if (mode == SuiteMode.OG_57K) plan.siHevc else false,
                                        legacy4k = if (mode == SuiteMode.OG_4K) plan.legacy4k else false,
                                        proBitrate = if (mode == SuiteMode.OG_4K || mode == SuiteMode.MENUS_ONLY) plan.proBitrate else false,
                                        hevc25 = if (mode == SuiteMode.OG_65K || mode == SuiteMode.SHUTTER_ONLY) false else plan.hevc25,
                                        hevc30 = if (mode.palOnly || mode == SuiteMode.SHUTTER_ONLY) false else plan.hevc30,
                                        precap = if (mode == SuiteMode.SHUTTER_ONLY) false else plan.precap,
                                        imolaMaster = if (mode == SuiteMode.SHUTTER_ONLY) false else plan.imolaMaster,
                                        tuneGrain = if (mode == SuiteMode.SHUTTER_ONLY) false else plan.tuneGrain,
                                        btMic = if (mode == SuiteMode.SHUTTER_ONLY) false else plan.btMic,
                                        afSpot = if (mode == SuiteMode.SHUTTER_ONLY) false else plan.afSpot,
                                        labFf60p2f = if (mode == SuiteMode.OG_MULTI || mode == SuiteMode.MENUS_ONLY) plan.labFf60p2f else false,
                                        labOg30p4k = if (mode == SuiteMode.MENUS_ONLY && nextFamily == TvFamily.NTSC) plan.labOg30p4k else false,
                                        labScope30p12b = if (mode == SuiteMode.MENUS_ONLY && nextFamily == TvFamily.NTSC) plan.labScope30p12b else false,
                                        labOg1080Hfr = if (mode == SuiteMode.MENUS_ONLY) plan.labOg1080Hfr else false,
                                        labOg1080120p = if (mode == SuiteMode.MENUS_ONLY) plan.labOg1080120p else false,
                                        labGate3Pal50 = if (mode == SuiteMode.MENUS_ONLY) plan.labGate3Pal50 else false,
                                        labScope120p = if (mode == SuiteMode.MENUS_ONLY) plan.labScope120p else false,
                                        highfpsScope = if (mode == SuiteMode.MENUS_ONLY) plan.highfpsScope else false,
                                        labPal50Ff = if (mode == SuiteMode.OG_MULTI && nextFamily == TvFamily.PAL) plan.labPal50Ff else false,
                                    )
                                )
                            },
                            label = { Text(mode.title) },
                            colors = FilterChipDefaults.filterChipColors(
                                selectedContainerColor = CinemaAmber,
                                selectedLabelColor = Color(0xFF0B0F14),
                            ),
                        )
                    }
                }
                Spacer(Modifier.height(6.dp))
                Text(
                    text = "${plan.mode.raster} (${plan.mode.aspect}) — ${plan.mode.summary}",
                    color = CinemaMuted,
                    fontSize = 12.sp,
                )
                Spacer(Modifier.height(4.dp))
                Text(
                    text = "Playback: ${plan.mode.playbackNote}",
                    color = CinemaSky,
                    fontSize = 11.sp,
                )
            }
        }

        // TV Family, Wake-Heal & Wave 24-28 Lab/Codec Switches
        item {
            CinemaCard(title = "TV STANDARD, WAKE-HEAL & LAB/CODEC OPTIONS") {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    TvFamily.entries.forEach { fam ->
                        FilterChip(
                            selected = plan.effectiveFamily() == fam,
                            enabled = !(plan.mode.palOnly && fam == TvFamily.NTSC),
                            onClick = {
                                onUpdatePlan(
                                    plan.copy(
                                        family = fam,
                                        hevc25 = if (fam == TvFamily.NTSC) false else plan.hevc25,
                                        hevc30 = if (fam == TvFamily.PAL) false else plan.hevc30,
                                        labGate3Pal50 = if (fam == TvFamily.NTSC) false else plan.labGate3Pal50,
                                        labOg30p4k = if (fam == TvFamily.PAL) false else plan.labOg30p4k,
                                        labScope30p12b = if (fam == TvFamily.PAL) false else plan.labScope30p12b,
                                        labPal50Ff = if (fam == TvFamily.NTSC) false else plan.labPal50Ff,
                                        labFf60p2f = if (fam == TvFamily.PAL && plan.mode == SuiteMode.OG_MULTI && plan.wakeHeal) false else plan.labFf60p2f,
                                    )
                                )
                            },
                            label = { Text(fam.label) },
                            colors = FilterChipDefaults.filterChipColors(
                                selectedContainerColor = CinemaAmber,
                                selectedLabelColor = Color(0xFF0B0F14),
                            ),
                        )
                    }
                }
                if (plan.mode != SuiteMode.SHUTTER_ONLY) {
                    ToggleRow(
                        label = "RAM-only CP Wake-Heal (Proven 911 ms; Off = --no-wake-heal)",
                        checked = plan.wakeHeal,
                        onCheckedChange = { on ->
                            onUpdatePlan(
                                plan.copy(
                                    wakeHeal = on,
                                    afSpot = if (on) false else plan.afSpot,
                                )
                            )
                        },
                    )
                    if (plan.mode == SuiteMode.OG_MULTI || plan.mode == SuiteMode.MENUS_ONLY) {
                        ToggleRow(
                            label = "--lab-ff60p-2f (Gate 2G v2 100% FF 4K 50p/60p)",
                            checked = plan.labFf60p2f,
                            onCheckedChange = { on ->
                                onUpdatePlan(
                                    plan.copy(
                                        labFf60p2f = on,
                                        labOg30p4k = if (on) false else plan.labOg30p4k,
                                        labScope30p12b = if (on) false else plan.labScope30p12b,
                                        labOg1080Hfr = if (on) false else plan.labOg1080Hfr,
                                        labOg1080120p = if (on) false else plan.labOg1080120p,
                                        labGate3Pal50 = if (on) false else plan.labGate3Pal50,
                                        labScope120p = if (on) false else plan.labScope120p,
                                        highfpsScope = if (on) false else plan.highfpsScope,
                                        labPal50Ff = if (on) false else plan.labPal50Ff,
                                        noFf60p = if (on) false else plan.noFf60p,
                                    )
                                )
                            },
                        )
                    }
                    ToggleRow(
                        label = "--imola-master (Imola2 Cinema Master: flat 16x16 SM_NONE + SAO=0 + DBF=-6)",
                        checked = plan.imolaMaster,
                        onCheckedChange = { on ->
                            onUpdatePlan(plan.copy(imolaMaster = on, tuneGrain = if (on) false else plan.tuneGrain))
                        },
                    )
                    ToggleRow(
                        label = "--tune-grain (Legacy Wave 25 SAO=0 / DBF=-6; prefer --imola-master)",
                        checked = plan.tuneGrain,
                        onCheckedChange = { on ->
                            onUpdatePlan(plan.copy(tuneGrain = on, imolaMaster = if (on) false else plan.imolaMaster))
                        },
                    )
                    ToggleRow(
                        label = "--bt-mic (Camera-Side BT Wireless Mic, Slot #24; Wake-Heal safe)",
                        checked = plan.btMic,
                        onCheckedChange = { onUpdatePlan(plan.copy(btMic = it)) },
                    )
                    ToggleRow(
                        label = "--af-spot (Custom Spot AF XS/XL/Bars; auto-sets --no-wake-heal)",
                        checked = plan.afSpot,
                        onCheckedChange = { on ->
                            onUpdatePlan(
                                plan.copy(
                                    afSpot = on,
                                    wakeHeal = if (on) false else plan.wakeHeal,
                                )
                            )
                        },
                    )
                    if (plan.mode == SuiteMode.MENUS_ONLY) {
                        if (plan.effectiveFamily() == TvFamily.NTSC) {
                            ToggleRow(
                                label = "--lab-og30p-4k (FF 4K 3:2 Open Gate @ 29.97p, +20.96 ms, 0 V-ROI)",
                                checked = plan.labOg30p4k,
                                onCheckedChange = { on ->
                                    onUpdatePlan(
                                        plan.copy(
                                            labOg30p4k = on,
                                            labScope30p12b = if (on) false else plan.labScope30p12b,
                                            labOg1080Hfr = if (on) false else plan.labOg1080Hfr,
                                            labOg1080120p = if (on) false else plan.labOg1080120p,
                                            labGate3Pal50 = if (on) false else plan.labGate3Pal50,
                                            labScope120p = if (on) false else plan.labScope120p,
                                            highfpsScope = if (on) false else plan.highfpsScope,
                                            labFf60p2f = if (on) false else plan.labFf60p2f,
                                        )
                                    )
                                },
                            )
                            ToggleRow(
                                label = "--lab-scope30p-12b (12-bit 4K 2.40:1 @ 29.97p, +12.23 ms; Proxy=Off)",
                                checked = plan.labScope30p12b,
                                onCheckedChange = { on ->
                                    onUpdatePlan(
                                        plan.copy(
                                            labScope30p12b = on,
                                            labOg30p4k = if (on) false else plan.labOg30p4k,
                                            labOg1080Hfr = if (on) false else plan.labOg1080Hfr,
                                            labOg1080120p = if (on) false else plan.labOg1080120p,
                                            labGate3Pal50 = if (on) false else plan.labGate3Pal50,
                                            labScope120p = if (on) false else plan.labScope120p,
                                            highfpsScope = if (on) false else plan.highfpsScope,
                                            labFf60p2f = if (on) false else plan.labFf60p2f,
                                        )
                                    )
                                },
                            )
                        }
                        ToggleRow(
                            label = "--lab-og1080-hfr (1080p 3:2 OG 50/60/100p; Proxy=Off)",
                            checked = plan.labOg1080Hfr,
                            onCheckedChange = { on ->
                                onUpdatePlan(
                                    plan.copy(
                                        labOg1080Hfr = on,
                                        labOg1080120p = if (on) false else plan.labOg1080120p,
                                        labOg30p4k = if (on) false else plan.labOg30p4k,
                                        labScope30p12b = if (on) false else plan.labScope30p12b,
                                        labGate3Pal50 = if (on) false else plan.labGate3Pal50,
                                        labScope120p = if (on) false else plan.labScope120p,
                                        highfpsScope = if (on) false else plan.highfpsScope,
                                        labFf60p2f = if (on) false else plan.labFf60p2f,
                                    )
                                )
                            },
                        )
                        ToggleRow(
                            label = "--lab-og1080-120p (Winner A4 91.4%-FF 1080p 3:2 @ 119.88p/100p; Proxy=Off)",
                            checked = plan.labOg1080120p,
                            onCheckedChange = { on ->
                                onUpdatePlan(
                                    plan.copy(
                                        labOg1080120p = on,
                                        labOg1080Hfr = if (on) false else plan.labOg1080Hfr,
                                        labOg30p4k = if (on) false else plan.labOg30p4k,
                                        labScope30p12b = if (on) false else plan.labScope30p12b,
                                        labGate3Pal50 = if (on) false else plan.labGate3Pal50,
                                        labScope120p = if (on) false else plan.labScope120p,
                                        highfpsScope = if (on) false else plan.highfpsScope,
                                        labFf60p2f = if (on) false else plan.labFf60p2f,
                                    )
                                )
                            },
                        )
                        if (plan.effectiveFamily() == TvFamily.PAL) {
                            ToggleRow(
                                label = "--lab-gate3-pal50 (PAL 50p 12-bit 2.40:1; Proxy=Off)",
                                checked = plan.labGate3Pal50,
                                onCheckedChange = { on ->
                                    onUpdatePlan(
                                        plan.copy(
                                            labGate3Pal50 = on,
                                            labOg30p4k = if (on) false else plan.labOg30p4k,
                                            labScope30p12b = if (on) false else plan.labScope30p12b,
                                            labOg1080Hfr = if (on) false else plan.labOg1080Hfr,
                                            labScope120p = if (on) false else plan.labScope120p,
                                            highfpsScope = if (on) false else plan.highfpsScope,
                                            labFf60p2f = if (on) false else plan.labFf60p2f,
                                        )
                                    )
                                },
                            )
                        }
                        ToggleRow(
                            label = "--lab-scope120p (FF 2.40:1 @ 120p/100p; Proxy=Off)",
                            checked = plan.labScope120p,
                            onCheckedChange = { on ->
                                onUpdatePlan(
                                    plan.copy(
                                        labScope120p = on,
                                        labOg30p4k = if (on) false else plan.labOg30p4k,
                                        labScope30p12b = if (on) false else plan.labScope30p12b,
                                        labOg1080Hfr = if (on) false else plan.labOg1080Hfr,
                                        labOg1080120p = if (on) false else plan.labOg1080120p,
                                        labGate3Pal50 = if (on) false else plan.labGate3Pal50,
                                        highfpsScope = if (on) false else plan.highfpsScope,
                                        labFf60p2f = if (on) false else plan.labFf60p2f,
                                    )
                                )
                            },
                        )
                    }
                }
                if (plan.effectiveFamily() == TvFamily.PAL && plan.mode != SuiteMode.OG_65K && plan.mode != SuiteMode.SHUTTER_ONLY) {
                    ToggleRow(
                        label = "--hevc25 (PAL 25p 10-bit 4:2:2 HEVC)",
                        checked = plan.hevc25,
                        onCheckedChange = { on ->
                            onUpdatePlan(
                                plan.copy(
                                    hevc25 = on,
                                    hevc30 = if (on) false else plan.hevc30,
                                    si = if (on) false else plan.si,
                                    siHevc = if (on) false else plan.siHevc,
                                )
                            )
                        },
                    )
                }
                if (plan.effectiveFamily() == TvFamily.NTSC && plan.mode != SuiteMode.SHUTTER_ONLY) {
                    ToggleRow(
                        label = "--hevc30 (NTSC 30p/29.97p 10-bit 4:2:2 HEVC)",
                        checked = plan.hevc30,
                        onCheckedChange = { on ->
                            onUpdatePlan(
                                plan.copy(
                                    hevc30 = on,
                                    hevc25 = if (on) false else plan.hevc25,
                                    si = if (on) false else plan.si,
                                    siHevc = if (on) false else plan.siHevc,
                                )
                            )
                        },
                    )
                }
                if (plan.mode == SuiteMode.OG_4K || plan.mode == SuiteMode.MENUS_ONLY) {
                    ToggleRow(
                        label = "--pro-bitrate (200M/280M/150M 4K Cinema Encoder)",
                        checked = plan.proBitrate,
                        onCheckedChange = { onUpdatePlan(plan.copy(proBitrate = it)) },
                    )
                }
                if (plan.mode == SuiteMode.OG_57K) {
                    ToggleRow(
                        label = "--si (5.7K All-Intra AVC XAVC S-I)",
                        checked = plan.si,
                        onCheckedChange = { on ->
                            onUpdatePlan(
                                plan.copy(
                                    si = on,
                                    siHevc = if (on) false else plan.siHevc,
                                    hevc25 = if (on) false else plan.hevc25,
                                    hevc30 = if (on) false else plan.hevc30,
                                )
                            )
                        },
                    )
                    ToggleRow(
                        label = "--si-hevc (5.7K All-Intra HEVC 300M)",
                        checked = plan.siHevc,
                        onCheckedChange = { on ->
                            onUpdatePlan(
                                plan.copy(
                                    siHevc = on,
                                    si = if (on) false else plan.si,
                                    hevc25 = if (on) false else plan.hevc25,
                                    hevc30 = if (on) false else plan.hevc30,
                                )
                            )
                        },
                    )
                }
                if (plan.mode == SuiteMode.OG_4K) {
                    ToggleRow(
                        label = "--legacy-4k (Legacy unconditional 4K tables)",
                        checked = plan.legacy4k,
                        onCheckedChange = { onUpdatePlan(plan.copy(legacy4k = it)) },
                    )
                }
                if (plan.mode != SuiteMode.SHUTTER_ONLY) {
                    ToggleRow(
                        label = "--precap (Experimental Pre-Capture R&D; auto-sets --no-sleepers)",
                        checked = plan.precap,
                        onCheckedChange = { on ->
                            val nextDisabled = plan.disabledModules.toMutableSet()
                            if (on) nextDisabled.add(ModuleToggle.SLEEPERS)
                            onUpdatePlan(plan.copy(precap = on, disabledModules = nextDisabled.toSet()))
                        },
                    )
                }
            }
        }

        // Feature Modules (all 36 v29.0 default-ON toggles)
        if (plan.mode != SuiteMode.SHUTTER_ONLY) {
            item {
                CinemaCard(title = "CINEMA & UTILITY MODULES (${ModuleToggle.entries.size})") {
                    val standaloneLab = plan.hasStandaloneLab()
                    ModuleToggle.entries
                        .filter {
                            !it.openGateOnly ||
                                plan.mode.openGate ||
                                (standaloneLab && (it == ModuleToggle.PLAY2560 || it == ModuleToggle.PLAY_CINEMA))
                        }
                        .forEach { mod ->
                            val enabled = mod !in plan.disabledModules
                            ToggleRow(
                                label = mod.label,
                                checked = enabled,
                                onCheckedChange = { on ->
                                    val next = plan.disabledModules.toMutableSet()
                                    var nextPrecap = plan.precap
                                    if (on) {
                                        next.remove(mod)
                                        if (mod == ModuleToggle.BIG6_PRO) next.remove(ModuleToggle.BIG6)
                                        if (mod == ModuleToggle.MAIN_CTRL) next.remove(ModuleToggle.FX3)
                                        if (mod == ModuleToggle.SLEEPERS) nextPrecap = false
                                    } else {
                                        next.add(mod)
                                        if (mod == ModuleToggle.BIG6) next.add(ModuleToggle.BIG6_PRO)
                                        if (mod == ModuleToggle.FX3) next.add(ModuleToggle.MAIN_CTRL)
                                    }
                                    onUpdatePlan(plan.copy(precap = nextPrecap, disabledModules = next.toSet()))
                                },
                            )
                        }
                }
            }
        }

        // Actions + Progress + Console
        item {
            CinemaCard(title = "VERIFY & APPLY") {
                if (errors.isNotEmpty()) {
                    Text(text = errors.joinToString("\n"), color = CinemaRed, fontSize = 12.sp)
                    Spacer(Modifier.height(6.dp))
                }
                if (warnings.isNotEmpty()) {
                    Text(text = warnings.joinToString("\n"), color = CinemaAmber, fontSize = 12.sp)
                    Spacer(Modifier.height(6.dp))
                }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    OutlinedButton(
                        onClick = onVerifyPackOffline,
                        enabled = !isBusy && errors.isEmpty(),
                        modifier = Modifier.weight(1f),
                    ) {
                        Text("Verify SHA-256", color = CinemaText)
                    }
                    OutlinedButton(
                        onClick = onProbeCameraUsb,
                        enabled = !isBusy,
                        modifier = Modifier.weight(1f),
                    ) {
                        Text("Probe USB", color = CinemaSky)
                    }
                }
                Spacer(Modifier.height(8.dp))
                Button(
                    onClick = { showApplyConfirm = true },
                    enabled = !isBusy && errors.isEmpty(),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = CinemaAmber,
                        contentColor = Color(0xFF0B0F14),
                    ),
                    modifier = Modifier.fillMaxWidth(),
                ) {
                    Text("Apply Suite over USB (${steps.size} Steps)", fontWeight = FontWeight.Bold)
                }
                Spacer(Modifier.height(10.dp))
                Text(text = progressStatus, color = CinemaText, fontSize = 12.sp)
                Spacer(Modifier.height(4.dp))
                LinearProgressIndicator(
                    progress = { progressFraction.coerceIn(0f, 1f) },
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(8.dp),
                    color = CinemaAmber,
                    trackColor = CinemaBorder,
                )
                Spacer(Modifier.height(10.dp))
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .background(Color(0xFF090C10), RoundedCornerShape(8.dp))
                        .padding(10.dp),
                ) {
                    logs.takeLast(14).forEach { line ->
                        val color = when {
                            line.startsWith("PASS") || line.startsWith("ALL ") -> CinemaGreen
                            line.startsWith("FAIL") -> CinemaRed
                            line.startsWith("===") -> CinemaAmber
                            else -> CinemaText
                        }
                        Text(
                            text = line,
                            color = color,
                            fontFamily = FontFamily.Monospace,
                            fontSize = 11.sp,
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun CinemaCard(
    title: String,
    content: @Composable () -> Unit,
) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(12.dp),
        colors = CardDefaults.cardColors(containerColor = CinemaSurface),
        border = BorderStroke(1.dp, CinemaBorder),
    ) {
        Column(modifier = Modifier.padding(14.dp)) {
            Text(
                text = title,
                color = CinemaAmber,
                fontSize = 11.sp,
                fontWeight = FontWeight.Bold,
                letterSpacing = 0.8.sp,
            )
            Spacer(Modifier.height(8.dp))
            content()
        }
    }
}

@Composable
private fun ToggleRow(
    label: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 2.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(text = label, color = CinemaText, fontSize = 13.sp, modifier = Modifier.weight(1f))
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            colors = SwitchDefaults.colors(
                checkedThumbColor = Color(0xFF0B0F14),
                checkedTrackColor = CinemaAmber,
            ),
        )
    }
}
