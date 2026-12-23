package org.a7ciiresearch.btmic.ui

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import org.a7ciiresearch.btmic.audio.ConnectionState
import org.a7ciiresearch.btmic.audio.StreamTelemetry
import org.a7ciiresearch.btmic.protocol.AudioCodecMode
import org.a7ciiresearch.btmic.protocol.SoftKneeGainLimiter
import org.a7ciiresearch.btmic.service.BtMicForegroundService
import java.util.Locale
import kotlin.math.roundToInt

private val StudioBg = Color(0xFF0E1116)
private val StudioSurface = Color(0xFF161B22)
private val StudioBorder = Color(0xFF2B3442)
private val StudioText = Color(0xFFE6EDF3)
private val StudioMuted = Color(0xFF9AA4B2)
private val StudioAmber = Color(0xFFF59E0B)
private val StudioGreen = Color(0xFF22C55E)
private val StudioSky = Color(0xFF38BDF8)
private val StudioRed = Color(0xFFEF4444)

private val StudioColors = darkColorScheme(
    primary = StudioAmber,
    onPrimary = Color(0xFF0B0F14),
    background = StudioBg,
    onBackground = StudioText,
    surface = StudioSurface,
    onSurface = StudioText,
    error = StudioRed,
)

data class PairedBtDevice(
    val name: String,
    val address: String,
    val isA7Cii: Boolean,
)

class MainActivity : ComponentActivity() {

    private val pairedDevices = mutableStateListOf<PairedBtDevice>()
    private var selectedDevice by mutableStateOf<PairedBtDevice?>(null)
    private var hasRequiredPermissions by mutableStateOf(false)

    private val permissionLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) {
        hasRequiredPermissions = checkPermissionsGranted()
        if (hasRequiredPermissions) {
            refreshPairedDevices()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hasRequiredPermissions = checkPermissionsGranted()
        if (hasRequiredPermissions) {
            refreshPairedDevices()
        } else {
            permissionLauncher.launch(requiredPermissions())
        }

        setContent {
            MaterialTheme(colorScheme = StudioColors) {
                val telemetry by BtMicForegroundService.telemetryFlow(this).collectAsState()
                Surface(modifier = Modifier.fillMaxSize(), color = StudioBg) {
                    BtMicScreen(
                        hasPermissions = hasRequiredPermissions,
                        devices = pairedDevices,
                        selected = selectedDevice,
                        telemetry = telemetry,
                        onRequestPermissions = { permissionLauncher.launch(requiredPermissions()) },
                        onRefreshDevices = { refreshPairedDevices() },
                        onSelectDevice = { selectedDevice = it },
                        onToggleStream = { toggleStreaming(telemetry) },
                        onToggleMute = { BtMicForegroundService.setMuted(this, !telemetry.muted) },
                        onSelectCodec = { BtMicForegroundService.setCodecMode(this, it) },
                        onGainChange = { BtMicForegroundService.setGainDb(this, it) },
                        onRequestRebind = { BtMicForegroundService.requestRebind(this) },
                        onOpenBluetoothSettings = {
                            startActivity(Intent(Settings.ACTION_BLUETOOTH_SETTINGS))
                        },
                    )
                }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        hasRequiredPermissions = checkPermissionsGranted()
        if (hasRequiredPermissions) {
            refreshPairedDevices()
        }
    }

    private fun requiredPermissions(): Array<String> {
        val perms = mutableListOf(Manifest.permission.RECORD_AUDIO)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            perms += Manifest.permission.BLUETOOTH_CONNECT
            perms += Manifest.permission.BLUETOOTH_SCAN
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            perms += Manifest.permission.POST_NOTIFICATIONS
        }
        return perms.toTypedArray()
    }

    private fun checkPermissionsGranted(): Boolean {
        val critical = mutableListOf(Manifest.permission.RECORD_AUDIO)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            critical += Manifest.permission.BLUETOOTH_CONNECT
        }
        return critical.all {
            ContextCompat.checkSelfPermission(this, it) == PackageManager.PERMISSION_GRANTED
        }
    }

    @SuppressLint("MissingPermission")
    private fun refreshPairedDevices() {
        val mgr = getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
        val adapter = mgr?.adapter ?: return
        val bonded = runCatching { adapter.bondedDevices }.getOrNull().orEmpty()
        val list = bonded.map { dev ->
            val name = dev.name?.takeIf { it.isNotBlank() } ?: "Unnamed BT Device"
            val upper = name.uppercase(Locale.US)
            val isCam = upper.contains("ILCE-7CM2") || upper.contains("A7C") || upper.contains("SONY")
            PairedBtDevice(name = name, address = dev.address, isA7Cii = isCam)
        }.sortedWith(compareByDescending<PairedBtDevice> { it.isA7Cii }.thenBy { it.name })

        pairedDevices.clear()
        pairedDevices.addAll(list)
        if (selectedDevice == null || list.none { it.address == selectedDevice?.address }) {
            selectedDevice = list.firstOrNull { it.isA7Cii } ?: list.firstOrNull()
        }
    }

    private fun toggleStreaming(telemetry: StreamTelemetry) {
        val isActive = telemetry.connectionState != ConnectionState.IDLE &&
            telemetry.connectionState != ConnectionState.ERROR
        if (isActive) {
            BtMicForegroundService.stopStreaming(this)
            return
        }
        val dev = selectedDevice ?: return
        BtMicForegroundService.startStreaming(this, dev.address, dev.name)
    }
}

@Composable
private fun BtMicScreen(
    hasPermissions: Boolean,
    devices: List<PairedBtDevice>,
    selected: PairedBtDevice?,
    telemetry: StreamTelemetry,
    onRequestPermissions: () -> Unit,
    onRefreshDevices: () -> Unit,
    onSelectDevice: (PairedBtDevice) -> Unit,
    onToggleStream: () -> Unit,
    onToggleMute: () -> Unit,
    onSelectCodec: (AudioCodecMode) -> Unit,
    onGainChange: (Float) -> Unit,
    onRequestRebind: () -> Unit,
    onOpenBluetoothSettings: () -> Unit,
) {
    val isActive = telemetry.connectionState != ConnectionState.IDLE &&
        telemetry.connectionState != ConnectionState.ERROR

    LazyColumn(
        modifier = Modifier
            .fillMaxSize()
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            HeaderAndStatusPill(
                telemetry = telemetry,
                onRequestRebind = onRequestRebind,
                onOpenBluetoothSettings = onOpenBluetoothSettings,
            )
        }

        if (!hasPermissions) {
            item {
                Card(
                    colors = CardDefaults.cardColors(containerColor = StudioSurface),
                    border = BorderStroke(1.dp, StudioAmber),
                ) {
                    Column(
                        modifier = Modifier.padding(14.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        Text(
                            text = "Microphone & Bluetooth permissions required",
                            color = StudioText,
                            fontWeight = FontWeight.SemiBold,
                        )
                        Button(
                            onClick = onRequestPermissions,
                            colors = ButtonDefaults.buttonColors(containerColor = StudioAmber),
                        ) {
                            Text("Grant Permissions", color = Color(0xFF0B0F14), fontWeight = FontWeight.Bold)
                        }
                    }
                }
            }
        }

        item {
            MeterAndPrimaryControlsCard(
                telemetry = telemetry,
                isActive = isActive,
                canStart = hasPermissions && selected != null,
                onToggleStream = onToggleStream,
                onToggleMute = onToggleMute,
            )
        }

        item {
            CodecAndGainCard(
                telemetry = telemetry,
                onSelectCodec = onSelectCodec,
                onGainChange = onGainChange,
            )
        }

        item {
            PairedCameraSelectorCard(
                devices = devices,
                selected = selected,
                enabled = !isActive,
                onRefresh = onRefreshDevices,
                onSelect = onSelectDevice,
                onOpenBluetoothSettings = onOpenBluetoothSettings,
            )
        }
    }
}

@Composable
private fun HeaderAndStatusPill(
    telemetry: StreamTelemetry,
    onRequestRebind: () -> Unit,
    onOpenBluetoothSettings: () -> Unit,
) {
    val (pillLabel, pillColor) = when {
        telemetry.staleBondHealed && telemetry.connectionState == ConnectionState.STREAMING ->
            "BOND HEALED • LIVE" to StudioGreen
        telemetry.connectionState == ConnectionState.STREAMING ->
            "SPP LIVE • ${telemetry.txKbps} kbps" to StudioGreen
        telemetry.connectionState == ConnectionState.CONNECTING ->
            "CONNECTING SPP" to StudioSky
        telemetry.connectionState == ConnectionState.RECONNECTING ->
            "AUTO-HEAL RETRY #${telemetry.reconnectAttempts}" to StudioAmber
        telemetry.connectionState == ConnectionState.STALE_BOND_HINT ->
            "STALE BOND DETECTED" to StudioRed
        telemetry.connectionState == ConnectionState.ERROR ->
            "ERROR" to StudioRed
        else ->
            "STANDBY" to StudioMuted
    }

    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = "a7C II Wireless Mic",
                color = StudioText,
                fontSize = 20.sp,
                fontWeight = FontWeight.Bold,
            )
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .background(pillColor.copy(alpha = 0.16f))
                    .padding(horizontal = 10.dp, vertical = 4.dp),
            ) {
                Text(
                    text = pillLabel,
                    color = pillColor,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold,
                    fontFamily = FontFamily.Monospace,
                )
            }
        }

        if (telemetry.staleBondHintVisible) {
            Card(
                colors = CardDefaults.cardColors(containerColor = StudioRed.copy(alpha = 0.12f)),
                border = BorderStroke(1.dp, StudioRed.copy(alpha = 0.6f)),
            ) {
                Column(
                    modifier = Modifier.padding(12.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Text(
                        text = telemetry.statusMessage,
                        color = StudioText,
                        fontSize = 12.sp,
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        OutlinedButton(onClick = onOpenBluetoothSettings) {
                            Text("BT Settings", color = StudioText, fontSize = 12.sp)
                        }
                        OutlinedButton(onClick = onRequestRebind) {
                            Text("Send Rebind", color = StudioAmber, fontSize = 12.sp)
                        }
                    }
                }
            }
        } else {
            Text(
                text = telemetry.statusMessage,
                color = StudioMuted,
                fontSize = 12.sp,
            )
        }
    }
}

@Composable
private fun MeterAndPrimaryControlsCard(
    telemetry: StreamTelemetry,
    isActive: Boolean,
    canStart: Boolean,
    onToggleStream: () -> Unit,
    onToggleMute: () -> Unit,
) {
    Card(
        colors = CardDefaults.cardColors(containerColor = StudioSurface),
        border = BorderStroke(1.dp, StudioBorder),
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            // Peak meter readout row + CLIP / LIM / REC badges
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(
                    text = String.format(Locale.US, "%5.1f dBFS", telemetry.phonePeakDbfs),
                    color = StudioText,
                    fontFamily = FontFamily.Monospace,
                    fontWeight = FontWeight.Bold,
                    fontSize = 15.sp,
                )
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    if (telemetry.cameraRecording) {
                        StatusBadge("REC", StudioRed)
                    }
                    if (telemetry.limiterEngaged) {
                        StatusBadge("LIM", StudioAmber)
                    }
                    if (telemetry.clipping || telemetry.cameraClipping) {
                        StatusBadge("CLIP", StudioRed)
                    }
                    if (telemetry.cameraConnectedAck) {
                        StatusBadge("BUF ${telemetry.cameraBufferFillMs}ms", StudioSky)
                    }
                }
            }

            // Segmented studio peak VU meter (-60..0 dBFS)
            SegmentedPeakVuMeter(dbfs = telemetry.phonePeakDbfs, muted = telemetry.muted)

            // Big Start/Stop + Mute controls
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Button(
                    onClick = onToggleStream,
                    enabled = isActive || canStart,
                    modifier = Modifier
                        .weight(1.6f)
                        .height(54.dp),
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = if (isActive) StudioRed else StudioAmber,
                    ),
                ) {
                    Text(
                        text = if (isActive) "Stop Wireless Mic" else "Start Wireless Mic",
                        color = if (isActive) StudioText else Color(0xFF0B0F14),
                        fontWeight = FontWeight.Bold,
                        fontSize = 15.sp,
                    )
                }

                OutlinedButton(
                    onClick = onToggleMute,
                    modifier = Modifier
                        .weight(0.8f)
                        .height(54.dp),
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(
                        width = 1.5.dp,
                        color = if (telemetry.muted) StudioRed else StudioBorder,
                    ),
                ) {
                    Text(
                        text = if (telemetry.muted) "MUTED" else "Mute",
                        color = if (telemetry.muted) StudioRed else StudioText,
                        fontWeight = FontWeight.Bold,
                    )
                }
            }

            // Compact telemetry strip
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(
                    text = "SRC ${telemetry.audioSourceLabel} • 48 kHz",
                    color = StudioMuted,
                    fontFamily = FontFamily.Monospace,
                    fontSize = 11.sp,
                )
                Text(
                    text = "PKT ${telemetry.framesSent} • UND ${telemetry.cameraUnderruns}",
                    color = StudioMuted,
                    fontFamily = FontFamily.Monospace,
                    fontSize = 11.sp,
                )
            }
        }
    }
}

@Composable
private fun SegmentedPeakVuMeter(dbfs: Float, muted: Boolean) {
    val segments = 24
    val norm = if (muted) 0f else ((dbfs + 60f) / 60f).coerceIn(0f, 1f)
    val litCount = (norm * segments).roundToInt().coerceIn(0, segments)

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .height(22.dp),
        horizontalArrangement = Arrangement.spacedBy(3.dp),
    ) {
        for (i in 0 until segments) {
            val activeColor = when {
                i >= 21 -> StudioRed    // -7.5 .. 0 dBFS
                i >= 16 -> StudioAmber  // -20 .. -7.5 dBFS
                else -> StudioGreen     // -60 .. -20 dBFS
            }
            val color = if (i < litCount) activeColor else Color(0xFF212833)
            Box(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
                    .clip(RoundedCornerShape(3.dp))
                    .background(color),
            )
        }
    }
}

@Composable
private fun StatusBadge(text: String, color: Color) {
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(6.dp))
            .background(color.copy(alpha = 0.2f))
            .padding(horizontal = 7.dp, vertical = 2.dp),
    ) {
        Text(
            text = text,
            color = color,
            fontFamily = FontFamily.Monospace,
            fontWeight = FontWeight.Bold,
            fontSize = 10.sp,
        )
    }
}

@Composable
private fun CodecAndGainCard(
    telemetry: StreamTelemetry,
    onSelectCodec: (AudioCodecMode) -> Unit,
    onGainChange: (Float) -> Unit,
) {
    Card(
        colors = CardDefaults.cardColors(containerColor = StudioSurface),
        border = BorderStroke(1.dp, StudioBorder),
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Text(
                text = "Link Codec",
                color = StudioText,
                fontWeight = FontWeight.SemiBold,
                fontSize = 13.sp,
            )

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                for (mode in AudioCodecMode.entries) {
                    val selected = telemetry.codecMode == mode
                    FilterChip(
                        selected = selected,
                        onClick = { onSelectCodec(mode) },
                        modifier = Modifier.weight(1f),
                        label = {
                            Text(
                                text = mode.shortLabel,
                                fontSize = 12.sp,
                                fontWeight = if (selected) FontWeight.Bold else FontWeight.Normal,
                            )
                        },
                        colors = FilterChipDefaults.filterChipColors(
                            selectedContainerColor = StudioAmber.copy(alpha = 0.22f),
                            selectedLabelColor = StudioAmber,
                        ),
                    )
                }
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(
                    text = "Input Gain (Soft-Knee Limiter -0.5 dBFS)",
                    color = StudioText,
                    fontSize = 13.sp,
                    fontWeight = FontWeight.SemiBold,
                )
                Text(
                    text = String.format(Locale.US, "%+.1f dB", telemetry.gainDb),
                    color = StudioAmber,
                    fontFamily = FontFamily.Monospace,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.sp,
                    modifier = Modifier.clickable { onGainChange(0.0f) },
                )
            }

            Slider(
                value = telemetry.gainDb,
                onValueChange = { raw ->
                    val stepped = (raw * 2f).roundToInt() / 2f
                    onGainChange(stepped)
                },
                valueRange = SoftKneeGainLimiter.MIN_GAIN_DB..SoftKneeGainLimiter.MAX_GAIN_DB,
                colors = SliderDefaults.colors(
                    thumbColor = StudioAmber,
                    activeTrackColor = StudioAmber,
                    inactiveTrackColor = StudioBorder,
                ),
            )
        }
    }
}

@Composable
private fun PairedCameraSelectorCard(
    devices: List<PairedBtDevice>,
    selected: PairedBtDevice?,
    enabled: Boolean,
    onRefresh: () -> Unit,
    onSelect: (PairedBtDevice) -> Unit,
    onOpenBluetoothSettings: () -> Unit,
) {
    Card(
        colors = CardDefaults.cardColors(containerColor = StudioSurface),
        border = BorderStroke(1.dp, StudioBorder),
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(
                    text = "Paired Camera (Bluetooth Classic)",
                    color = StudioText,
                    fontWeight = FontWeight.SemiBold,
                    fontSize = 13.sp,
                )
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    OutlinedButton(onClick = onRefresh, enabled = enabled) {
                        Text("Refresh", color = StudioText, fontSize = 11.sp)
                    }
                    OutlinedButton(onClick = onOpenBluetoothSettings) {
                        Text("Pair", color = StudioSky, fontSize = 11.sp)
                    }
                }
            }

            if (devices.isEmpty()) {
                Text(
                    text = "No paired Bluetooth devices found. Pair ILCE-7CM2 in Android Bluetooth settings.",
                    color = StudioMuted,
                    fontSize = 12.sp,
                )
            } else {
                for (dev in devices) {
                    val isSelected = selected?.address == dev.address
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(8.dp))
                            .background(
                                if (isSelected) StudioAmber.copy(alpha = 0.14f) else Color(0xFF12171F)
                            )
                            .clickable(enabled = enabled) { onSelect(dev) }
                            .padding(horizontal = 12.dp, vertical = 10.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Column {
                            Text(
                                text = dev.name,
                                color = if (isSelected) StudioAmber else StudioText,
                                fontWeight = if (isSelected) FontWeight.Bold else FontWeight.Medium,
                                fontSize = 14.sp,
                            )
                            Text(
                                text = dev.address,
                                color = StudioMuted,
                                fontFamily = FontFamily.Monospace,
                                fontSize = 11.sp,
                            )
                        }
                        if (dev.isA7Cii) {
                            Spacer(modifier = Modifier.width(8.dp))
                            StatusBadge("SONY", StudioGreen)
                        }
                    }
                }
            }
        }
    }
}
