package org.a7ciiresearch.loader.usb

import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbDeviceConnection
import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import android.hardware.usb.UsbManager
import org.a7ciiresearch.loader.model.PinManifest
import org.a7ciiresearch.loader.model.StepDescriptor
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest

/**
 * Native Android USB-C OTG Host transport for Sony ILCE-7CM2 (a7C II, Ver. 2.01).
 *
 * Implements the exact public wire protocol documented in apps/PROTOCOL_SPEC.md:
 *  1. USB Mass Storage Bulk-Only Transport (CBW/CSW + SCSI TEST UNIT READY / INQUIRY) on 054C:0E8A
 *  2. Vendor Control Transfers START_SENSER / STOP_SENSER (bmRequestType = 0x43)
 *  3. Senser 516-byte AuthPacket challenge/response framing (delegating key material to a
 *     user-supplied SenserKeyProvider — zero proprietary Sony constants in source)
 *  4. Senser 12-byte little-endian packet framing (<IHHBBBB) + 1 MiB chunked 512B-aligned reader
 *  5. Strictly guarded PFUNC_ADJUST (0x40) / category 0x1001 Jiritsu file commands with
 *     mandatory pre-send SHA-256 verification and guaranteed FILE_DELETE2 + STOP_SENSER teardown.
 */
object SonyUsbConstants {
    const val SONY_VID = 0x054C
    const val PID_A7CII_MSC = 0x0E8A
    const val PID_SENSER_MODERN = 0x0336
    const val PID_SENSER_LEGACY = 0x02A9 // Deprecated legacy PID — strictly refused
    const val PID_STUCK_SERVICE = 0x096F // Stuck Sony Service PID requiring battery pull

    val SERVICE_PIDS = setOf(PID_SENSER_MODERN)

    const val EXPECTED_MODEL = "ILCE-7CM2"
    const val EXPECTED_FIRMWARE = "2.01"
    const val EXPECTED_BUILD_ID = "32014_05.2025101101"
    const val EXPECTED_CHASSIS = "CXD90057+CXD90058"

    // USB Control Transfer: CTRL_OUT (0x00) | CTRL_TYPE_VENDOR (0x40) | CTRL_RECIPIENT_OTHER (0x03)
    const val BM_REQUEST_VENDOR_OTHER_OUT = 0x43
    const val VENDOR_REQ_SENSER = 0x01
    const val START_SENSER_VALUE = 0x37FF
    const val START_SENSER_INDEX = 0xD7AA
    const val STOP_SENSER_VALUE = 0xC800
    const val STOP_SENSER_INDEX = 0x2855

    // Senser service protocol framing
    const val SENSER_HEADER_SIZE = 12
    const val SENSER_PART_MAX = 0x100000
    const val MAX_SERVICE_READ_BYTES = 16 * 1024 * 1024 // 16 MiB hard cap on Senser replies
    const val USB_PACKET_SIZE = 512
    const val MAX_LIBRARY_BYTES = 65_520

    const val PFUNC_ADJUST = 0x0040
    const val CATEGORY_JIRITSU = 0x1001
    const val CMD_SET_FILE_PATH = 0x400F
    const val CMD_SET_FILE2 = 0x4010
    const val CMD_GET_FILE2 = 0x4011
    const val CMD_FILE_DELETE2 = 0x4012

    // Jiritsu uint32_le status codes
    const val ST_OK = 0x00000000
    const val ST_LOAD_FAILED = 0x10000000
    const val ST_NO_FILE = 0x10000006
    const val ST_REMOVE_FAILED = 0x1000000B
    const val ST_BUSY = 0x10000011

    // Strictly allowlisted read-only 5-partition Ver. 2.01 identity paths (GET_FILE2 only)
    const val PATH_DEVICE_INFO = "../../usr/share/pmbp/DeviceInfo.xml"
    const val PATH_VERSION_TXT = "../../version.txt"
    const val PATH_CHASSIS = "../../root/chassis"
    const val PATH_LAYOUT_MENU = "../../usr/share/app/LayoutMaster_Menu.uxc"
    const val PATH_DMM_CFG = "../../cp/DmmCfg.bin"

    // Strictly allowlisted volatile staging/result/busy paths
    const val PATH_LIB_JIT = "/tmp/jiritsu/libJit.so"
    const val PATH_RESULT = "../../tmp_wbshd/readcheck_result.txt"
    const val PATH_BUSY = "../../tmp/jbusy"

    val IDENTITY_PATHS = setOf(
        PATH_DEVICE_INFO,
        PATH_VERSION_TXT,
        PATH_CHASSIS,
        PATH_LAYOUT_MENU,
        PATH_DMM_CFG,
    )

    val ALLOWED_PATHS = setOf(
        PATH_DEVICE_INFO,
        PATH_VERSION_TXT,
        PATH_CHASSIS,
        PATH_LAYOUT_MENU,
        PATH_DMM_CFG,
        PATH_LIB_JIT,
        PATH_RESULT,
        PATH_BUSY,
    )

    const val DEFAULT_TIMEOUT_MS = 15_000
    const val SET_FILE2_TIMEOUT_MS = 30_000
}

enum class CameraUsbMode {
    DISCONNECTED,
    MASS_STORAGE,
    SERVICE_MODE,
    STUCK_SERVICE,
    OTHER_SONY,
}

data class UsbCameraInfo(
    val device: UsbDevice?,
    val mode: CameraUsbMode,
    val hasPermission: Boolean,
) {
    val vidPid: String
        get() = device?.let { "%04X:%04X".format(it.vendorId, it.productId) } ?: "----:----"
}

/**
 * Pluggable provider for Senser challenge-response digest computation.
 * Implementations load locally supplied Sony-PMCA-RE key material offline;
 * zero proprietary key bytes are embedded in this open-source repository.
 */
interface SenserKeyProvider {
    fun computeChallengeDigest(
        roundIndex: Int,
        productId: Int,
        challengeReturnCode: Int,
        challengeBytes: ByteArray,
    ): ByteArray
}

class GuardRefusalException(message: String) : IOException("USB Guard Refusal: $message")

data class IdentityProbe(
    val name: String,
    val wirePath: String,
    val expectedLen: Int,
    val expectedSha256: String,
    val partition: String,
    val expectedAscii: String? = null,
)

data class IdentityProbeResult(
    val name: String,
    val wirePath: String,
    val partition: String,
    val bytes: Int,
    val sha256: String,
)

data class CameraIdentityReport(
    val verified: Boolean,
    val model: String,
    val firmware: String,
    val buildId: String,
    val chassis: String,
    val probes: List<IdentityProbeResult>,
)

/**
 * Mandatory ILCE-7CM2 Ver. 2.01 (32014_05.2025101101) USB VID:PID & 5-partition read-only
 * identity gate mirroring tools/camera_identity_gate.py.
 *
 * Clean-room policy: stores ONLY expected byte lengths, SHA-256 digests, and short ASCII
 * platform stamps — zero Sony binary payloads are bundled.
 */
object SonyUsbIdentityGate {
    private const val HEX_CHARS = "0123456789abcdef"
    private val HEX64 = Regex("^[0-9a-fA-F]{64}$")

    val IDENTITY_PROBES: List<IdentityProbe> = listOf(
        IdentityProbe(
            name = "DeviceInfo.xml",
            wirePath = SonyUsbConstants.PATH_DEVICE_INFO,
            expectedLen = 517,
            expectedSha256 = "e44713178fad970870ead845c93abdfcf150c418de11b306da91f2d09d67c1b7",
            partition = "nflasha15:/usr",
        ),
        IdentityProbe(
            name = "version.txt",
            wirePath = SonyUsbConstants.PATH_VERSION_TXT,
            expectedLen = 19,
            expectedSha256 = "78f5c0e07e722e356a744b12f439fb492daa286409f49d471a5ebf7fdbb196c7",
            partition = "nflasha7:/",
            expectedAscii = SonyUsbConstants.EXPECTED_BUILD_ID,
        ),
        IdentityProbe(
            name = "chassis",
            wirePath = SonyUsbConstants.PATH_CHASSIS,
            expectedLen = 18,
            expectedSha256 = "7880368a5b3a8efe7e19337e225fc1248dca9e8f1f96eb111823eb66588417e1",
            partition = "nflasha7:/",
            expectedAscii = SonyUsbConstants.EXPECTED_CHASSIS,
        ),
        IdentityProbe(
            name = "LayoutMaster_Menu.uxc",
            wirePath = SonyUsbConstants.PATH_LAYOUT_MENU,
            expectedLen = 3636,
            expectedSha256 = "281ea2348ba605ceb4807c013382b0c408155b31316fdad36e8e229b8a35ed44",
            partition = "nflasha15:/usr",
        ),
        IdentityProbe(
            name = "DmmCfg.bin",
            wirePath = SonyUsbConstants.PATH_DMM_CFG,
            expectedLen = 43508,
            expectedSha256 = "d3466cee62fd86d927236a2c6c37dd633f76cdc181b4ad07a9863696aab76660",
            partition = "nflasha8:/cp",
        ),
    )

    fun sha256Hex(data: ByteArray): String {
        val digest = MessageDigest.getInstance("SHA-256").digest(data)
        val sb = StringBuilder(digest.size * 2)
        for (b in digest) {
            val v = b.toInt() and 0xFF
            sb.append(HEX_CHARS[v ushr 4])
            sb.append(HEX_CHARS[v and 0x0F])
        }
        return sb.toString()
    }

    private fun constantTimeEqualsLower(a: String, b: String): Boolean {
        val la = a.lowercase()
        val lb = b.lowercase()
        if (la.length != lb.length || la.isEmpty()) return false
        var diff = 0
        for (i in la.indices) {
            diff = diff or (la[i].code xor lb[i].code)
        }
        return diff == 0
    }

    fun verifyMscDeviceId(vendorId: Int, productId: Int) {
        if (vendorId != SonyUsbConstants.SONY_VID || productId != SonyUsbConstants.PID_A7CII_MSC) {
            val got = "%04X:%04X".format(vendorId, productId)
            throw GuardRefusalException(
                "IDENTITY REFUSED: expected ${SonyUsbConstants.EXPECTED_MODEL} Mass Storage 054C:0E8A " +
                    "before START_SENSER, got $got. Nothing was switched, written, or deleted."
            )
        }
    }

    fun verifyServiceDeviceId(vendorId: Int, productId: Int) {
        if (vendorId != SonyUsbConstants.SONY_VID || productId !in SonyUsbConstants.SERVICE_PIDS) {
            val got = "%04X:%04X".format(vendorId, productId)
            throw GuardRefusalException(
                "IDENTITY REFUSED: expected ${SonyUsbConstants.EXPECTED_MODEL} Service Mode 054C:0336 " +
                    "(legacy 0x02A9 refused), got $got. Nothing was staged, written, or deleted."
            )
        }
    }

    fun verifyStartSenserDeviceId(vendorId: Int, productId: Int) {
        val okMsc = vendorId == SonyUsbConstants.SONY_VID && productId == SonyUsbConstants.PID_A7CII_MSC
        val okSvc = vendorId == SonyUsbConstants.SONY_VID && productId in SonyUsbConstants.SERVICE_PIDS
        if (!okMsc && !okSvc) {
            val got = "%04X:%04X".format(vendorId, productId)
            throw GuardRefusalException(
                "IDENTITY REFUSED: START_SENSER requires ${SonyUsbConstants.EXPECTED_MODEL} MSC 054C:0E8A " +
                    "or Service 054C:0336, got $got. Nothing was switched, written, or deleted."
            )
        }
    }

    fun verifyAllPartitions(
        readFile: (String) -> Pair<Boolean, ByteArray>,
        probes: List<IdentityProbe> = IDENTITY_PROBES,
    ): CameraIdentityReport {
        val matchesCanonical = probes.size == IDENTITY_PROBES.size &&
            probes.indices.all { idx ->
                val p = probes[idx]
                val canon = IDENTITY_PROBES[idx]
                p.wirePath == canon.wirePath &&
                    p.expectedLen == canon.expectedLen &&
                    constantTimeEqualsLower(p.expectedSha256, canon.expectedSha256) &&
                    p.expectedAscii == canon.expectedAscii
            }
        if (!matchesCanonical) {
            throw GuardRefusalException(
                "IDENTITY REFUSED: custom or non-canonical identity probes are blocked; " +
                    "canonical ILCE-7CM2 Ver. 2.01 IDENTITY_PROBES digests are required."
            )
        }
        return verifyPartitionsInternal(readFile, IDENTITY_PROBES)
    }

    internal fun verifyAllPartitionsForUnitTest(
        readFile: (String) -> Pair<Boolean, ByteArray>,
        testProbes: List<IdentityProbe>,
    ): CameraIdentityReport {
        val validPathsAndStamps = testProbes.size == IDENTITY_PROBES.size &&
            testProbes.indices.all { idx ->
                val p = testProbes[idx]
                val canon = IDENTITY_PROBES[idx]
                p.wirePath == canon.wirePath && p.expectedAscii == canon.expectedAscii
            }
        if (!validPathsAndStamps) {
            throw GuardRefusalException(
                "IDENTITY REFUSED: invalid synthetic 5-partition probe list."
            )
        }
        return verifyPartitionsInternal(readFile, testProbes)
    }

    private fun verifyPartitionsInternal(
        readFile: (String) -> Pair<Boolean, ByteArray>,
        probes: List<IdentityProbe>,
    ): CameraIdentityReport {
        val results = ArrayList<IdentityProbeResult>(probes.size)
        var seenBuild = SonyUsbConstants.EXPECTED_BUILD_ID
        var seenChassis = SonyUsbConstants.EXPECTED_CHASSIS

        for (probe in probes) {
            if (probe.wirePath !in SonyUsbConstants.IDENTITY_PATHS ||
                probe.expectedLen <= 0 ||
                !HEX64.matches(probe.expectedSha256)
            ) {
                throw GuardRefusalException("IDENTITY REFUSED: malformed identity probe '${probe.name}'.")
            }
            val (present, raw) = try {
                readFile(probe.wirePath)
            } catch (e: GuardRefusalException) {
                throw e
            } catch (e: Exception) {
                throw GuardRefusalException(
                    "IDENTITY REFUSED: unreadable ${probe.name} [${probe.partition}] " +
                        "(${e.javaClass.simpleName}: ${e.message}); nothing was staged, written, or deleted."
                )
            }
            if (!present || raw.isEmpty()) {
                throw GuardRefusalException(
                    "IDENTITY REFUSED: ${probe.name} [${probe.partition}] missing or unreadable on camera; " +
                        "expected ${SonyUsbConstants.EXPECTED_MODEL} Ver. ${SonyUsbConstants.EXPECTED_FIRMWARE} " +
                        "build ${SonyUsbConstants.EXPECTED_BUILD_ID}. Nothing was staged, written, or deleted."
                )
            }
            val actualSha = sha256Hex(raw)
            val preview = if (probe.expectedAscii != null) {
                String(raw, 0, minOf(raw.size, 48), Charsets.US_ASCII).trim()
            } else {
                null
            }
            if (raw.size != probe.expectedLen || !constantTimeEqualsLower(actualSha, probe.expectedSha256)) {
                val extra = if (preview != null) ", got text='$preview' vs expected='${probe.expectedAscii}'" else ""
                val knownNote = if (probe.name == "version.txt" && preview == "32014_05.2025092301") {
                    " [Known earlier Ver. 2.01 build 32014_05.2025092301 is intentionally blocked for safety — see Issue #15.]"
                } else {
                    ""
                }
                throw GuardRefusalException(
                    "IDENTITY REFUSED: ${probe.name} [${probe.partition}] mismatch — got ${raw.size} B " +
                        "sha256=${actualSha.take(16)}..., expected ${probe.expectedLen} B " +
                        "sha256=${probe.expectedSha256.take(16)}...$extra; target is ${SonyUsbConstants.EXPECTED_MODEL} " +
                        "Ver. ${SonyUsbConstants.EXPECTED_FIRMWARE} build ${SonyUsbConstants.EXPECTED_BUILD_ID}. " +
                        "Nothing was staged, written, or deleted.$knownNote"
                )
            }
            if (probe.expectedAscii != null) {
                val text = String(raw, Charsets.US_ASCII).trim()
                if (text != probe.expectedAscii) {
                    throw GuardRefusalException(
                        "IDENTITY REFUSED: ${probe.name} text '$text' != '${probe.expectedAscii}'. " +
                            "Nothing was staged, written, or deleted."
                    )
                }
                if (probe.name == "version.txt") seenBuild = text
                if (probe.name == "chassis") seenChassis = text
            }
            results.add(
                IdentityProbeResult(
                    name = probe.name,
                    wirePath = probe.wirePath,
                    partition = probe.partition,
                    bytes = raw.size,
                    sha256 = actualSha,
                )
            )
        }

        return CameraIdentityReport(
            verified = true,
            model = SonyUsbConstants.EXPECTED_MODEL,
            firmware = SonyUsbConstants.EXPECTED_FIRMWARE,
            buildId = seenBuild,
            chassis = seenChassis,
            probes = results,
        )
    }
}

class SonyUsbSessionHandle(
    val device: UsbDevice,
    val connection: UsbDeviceConnection,
    private val usbInterface: UsbInterface,
    val bulkOut: UsbEndpoint,
    val bulkIn: UsbEndpoint,
) : AutoCloseable {

    fun writeBulk(data: ByteArray, timeoutMs: Int = SonyUsbConstants.DEFAULT_TIMEOUT_MS) {
        var offset = 0
        while (offset < data.size) {
            val chunkLen = minOf(data.size - offset, 16_384)
            val chunk = if (offset == 0 && chunkLen == data.size) {
                data
            } else {
                data.copyOfRange(offset, offset + chunkLen)
            }
            val written = connection.bulkTransfer(bulkOut, chunk, chunk.size, timeoutMs)
            if (written <= 0) {
                throw IOException("USB bulk OUT failed at offset $offset / ${data.size} (rc=$written)")
            }
            offset += written
        }
    }

    fun readBulk(maxLen: Int, timeoutMs: Int = SonyUsbConstants.DEFAULT_TIMEOUT_MS): ByteArray {
        val buf = ByteArray(maxLen)
        val n = connection.bulkTransfer(bulkIn, buf, maxLen, timeoutMs)
        if (n < 0) {
            throw IOException("USB bulk IN failed (asked=$maxLen, rc=$n)")
        }
        return if (n == maxLen) buf else buf.copyOf(n)
    }

    fun sendVendorControlOut(request: Int, value: Int, index: Int) {
        val isStart =
            request == SonyUsbConstants.VENDOR_REQ_SENSER &&
                value == SonyUsbConstants.START_SENSER_VALUE &&
                index == SonyUsbConstants.START_SENSER_INDEX
        val isStop =
            request == SonyUsbConstants.VENDOR_REQ_SENSER &&
                value == SonyUsbConstants.STOP_SENSER_VALUE &&
                index == SonyUsbConstants.STOP_SENSER_INDEX
        if (!isStart && !isStop) {
            throw GuardRefusalException(
                "Vendor control transfer (req=$request, val=0x${value.toString(16)}, idx=0x${index.toString(16)}) blocked."
            )
        }
        if (isStart) {
            SonyUsbIdentityGate.verifyStartSenserDeviceId(device.vendorId, device.productId)
        }
        val rc = connection.controlTransfer(
            SonyUsbConstants.BM_REQUEST_VENDOR_OTHER_OUT,
            request,
            value,
            index,
            null,
            0,
            SonyUsbConstants.DEFAULT_TIMEOUT_MS,
        )
        if (rc < 0) {
            throw IOException("USB vendor control transfer failed (rc=$rc)")
        }
    }

    override fun close() {
        runCatching { connection.releaseInterface(usbInterface) }
        runCatching { connection.close() }
    }

    companion object {
        fun open(usbManager: UsbManager, device: UsbDevice): SonyUsbSessionHandle {
            if (device.interfaceCount <= 0) {
                throw IOException("Sony USB device exposes no interfaces.")
            }
            val iface = device.getInterface(0)
            var epIn: UsbEndpoint? = null
            var epOut: UsbEndpoint? = null
            for (i in 0 until iface.endpointCount) {
                val ep = iface.getEndpoint(i)
                if (ep.type == UsbConstants.USB_ENDPOINT_XFER_BULK) {
                    if (ep.direction == UsbConstants.USB_DIR_IN && epIn == null) {
                        epIn = ep
                    } else if (ep.direction == UsbConstants.USB_DIR_OUT && epOut == null) {
                        epOut = ep
                    }
                }
            }
            if (epIn == null || epOut == null) {
                throw IOException("Required Bulk IN/OUT endpoints not found on interface 0.")
            }
            val conn = usbManager.openDevice(device)
                ?: throw IOException("UsbManager.openDevice() returned null — check USB permission.")
            // force = true asks Android kernel to detach mass-storage driver without root
            if (!conn.claimInterface(iface, true)) {
                conn.close()
                throw IOException("Failed to claim USB interface 0.")
            }
            return SonyUsbSessionHandle(device, conn, iface, epOut, epIn)
        }
    }
}

/**
 * USB Mass Storage Bulk-Only Transport (CBW/CSW) framing for Phase 1 camera verification
 * on 054C:0E8A before initiating the Senser switch.
 */
class MscBulkTransport(private val handle: SonyUsbSessionHandle) {
    private var tagCounter = 1

    init {
        SonyUsbIdentityGate.verifyMscDeviceId(handle.device.vendorId, handle.device.productId)
    }

    data class ScsiInquiry(
        val vendor: String,
        val product: String,
    ) {
        val isSonyCamera: Boolean
            get() = vendor == "Sony" && (product == "DSC" || product == "Camcorder")
    }

    private fun buildCbw(direction: Byte, cdb: ByteArray, dataTransferLength: Int): Pair<Int, ByteArray> {
        val tag = tagCounter++
        val buf = ByteBuffer.allocate(31).order(ByteOrder.LITTLE_ENDIAN)
        buf.put("USBC".toByteArray(Charsets.US_ASCII))
        buf.putInt(tag)
        buf.putInt(dataTransferLength)
        buf.put(direction)
        buf.put(0.toByte()) // LUN 0
        buf.put(cdb.size.toByte())
        buf.put(cdb)
        while (buf.position() < 31) {
            buf.put(0.toByte())
        }
        return tag to buf.array()
    }

    private fun readCsw(expectedTag: Int): Int {
        val raw = handle.readBulk(13)
        if (raw.size != 13) {
            throw IOException("Short CSW: ${raw.size} bytes (expected 13)")
        }
        val sig = String(raw, 0, 4, Charsets.US_ASCII)
        if (sig != "USBS") {
            throw IOException("Invalid CSW signature: $sig")
        }
        val bb = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN)
        val tag = bb.getInt(4)
        if (tag != expectedTag) {
            throw IOException("CSW tag mismatch: got $tag, expected $expectedTag")
        }
        return raw[12].toInt() and 0xFF
    }

    fun testUnitReady(): Boolean {
        val cdb = byteArrayOf(0x00, 0, 0, 0, 0, 0)
        val (tag, cbw) = buildCbw(direction = 0x00, cdb = cdb, dataTransferLength = 0)
        handle.writeBulk(cbw)
        val status = readCsw(tag)
        if (status != 0) {
            requestSense()
            return false
        }
        return true
    }

    fun inquiry(): ScsiInquiry {
        val len = 36
        val cdb = byteArrayOf(0x12, 0, 0, 0, len.toByte(), 0)
        val (tag, cbw) = buildCbw(direction = 0x80.toByte(), cdb = cdb, dataTransferLength = len)
        handle.writeBulk(cbw)
        val data = handle.readBulk(len)
        val status = readCsw(tag)
        if (status != 0 || data.size < 32) {
            throw IOException("SCSI INQUIRY failed (status=$status, bytes=${data.size})")
        }
        val vendor = String(data, 8, 8, Charsets.US_ASCII).trim()
        val product = String(data, 16, 16, Charsets.US_ASCII).trim()
        return ScsiInquiry(vendor = vendor, product = product)
    }

    fun requestSense(): ByteArray {
        val len = 18
        val cdb = byteArrayOf(0x03, 0, 0, 0, len.toByte(), 0)
        val (tag, cbw) = buildCbw(direction = 0x80.toByte(), cdb = cdb, dataTransferLength = len)
        handle.writeBulk(cbw)
        val data = handle.readBulk(len)
        readCsw(tag)
        return data
    }
}

/**
 * Senser START/STOP & 516-byte AuthPacket challenge-response handler.
 */
class SenserAuthClient(
    private val handle: SonyUsbSessionHandle,
    private val keyProvider: SenserKeyProvider,
) {
    fun startSenserFromMsc() {
        SonyUsbIdentityGate.verifyMscDeviceId(handle.device.vendorId, handle.device.productId)
        runCatching {
            handle.sendVendorControlOut(
                SonyUsbConstants.VENDOR_REQ_SENSER,
                SonyUsbConstants.START_SENSER_VALUE,
                SonyUsbConstants.START_SENSER_INDEX,
            )
        }
    }

    fun startSenser() {
        // Must validate VID:PID outside runCatching so GuardRefusalException always aborts!
        SonyUsbIdentityGate.verifyStartSenserDeviceId(handle.device.vendorId, handle.device.productId)
        runCatching {
            handle.sendVendorControlOut(
                SonyUsbConstants.VENDOR_REQ_SENSER,
                SonyUsbConstants.START_SENSER_VALUE,
                SonyUsbConstants.START_SENSER_INDEX,
            )
        }
    }

    fun stopSenser() {
        runCatching {
            handle.sendVendorControlOut(
                SonyUsbConstants.VENDOR_REQ_SENSER,
                SonyUsbConstants.STOP_SENSER_VALUE,
                SonyUsbConstants.STOP_SENSER_INDEX,
            )
        }
    }

    private fun sendAuthPacket(cmd: Int, payload: ByteArray = ByteArray(0)): Pair<Int, ByteArray> {
        val pkt = ByteBuffer.allocate(516).order(ByteOrder.BIG_ENDIAN)
        pkt.putShort((cmd.inv() and 0xFFFF).toShort())
        pkt.putShort(0)
        pkt.put(payload, 0, minOf(payload.size, 512))
        handle.writeBulk(pkt.array())

        val resp = handle.readBulk(516)
        if (resp.size < 4) {
            throw IOException("Truncated Senser AuthPacket (${resp.size} bytes)")
        }
        val rb = ByteBuffer.wrap(resp).order(ByteOrder.BIG_ENDIAN)
        val rawCmd = rb.short.toInt() and 0xFFFF
        val salt = rb.short.toInt() and 0xFFFF
        val ret = ((rawCmd.inv() and 0xFFFF) - salt) and 0xFFFF
        val data = if (resp.size > 4) resp.copyOfRange(4, resp.size) else ByteArray(0)
        return ret to data
    }

    fun authenticate() {
        SonyUsbIdentityGate.verifyStartSenserDeviceId(handle.device.vendorId, handle.device.productId)
        val pid = handle.device.productId
        for (round in 0 until 3) {
            val (ret, challenge) = sendAuthPacket(1)
            if (ret != 2 && ret != 8) {
                throw IOException("Unexpected Senser auth challenge code: $ret")
            }
            val digest = keyProvider.computeChallengeDigest(round, pid, ret, challenge)
            val body = ByteArray(1 + digest.size)
            body[0] = 0x01
            System.arraycopy(digest, 0, body, 1, digest.size)
            val (ack, _) = sendAuthPacket(3, body)
            if (ack != 4) {
                throw IOException("Unexpected Senser auth response ack: $ack (round $round)")
            }
        }
        val (finRet, finData) = sendAuthPacket(5)
        if (finRet != 6 || finData.isEmpty() || (finData[0].toInt() and 0xFF) != 1) {
            throw IOException("Senser auth finalize failed (ret=$finRet)")
        }
    }
}

/**
 * Guarded Senser Service Mode client for 054C:0336 implementing the exact
 * one-session Jiritsu step loop with mandatory pre-send SHA-256 verification.
 */
class SenserServiceClient(private val handle: SonyUsbSessionHandle) {
    private var sequence = 1
    private var selectedPath: String? = null
    private var identityVerified = false

    init {
        SonyUsbIdentityGate.verifyServiceDeviceId(handle.device.vendorId, handle.device.productId)
    }

    data class JiritsuReply(
        val status: Int,
        val payload: ByteArray,
    )

    private fun readHeader(timeoutMs: Int = SonyUsbConstants.DEFAULT_TIMEOUT_MS): IntArray {
        var raw = ByteArray(0)
        var lastError: IOException? = null
        for (attempt in 0 until 4) {
            try {
                raw = handle.readBulk(SonyUsbConstants.SENSER_HEADER_SIZE, timeoutMs)
                if (raw.isNotEmpty()) break
            } catch (e: IOException) {
                lastError = e
                // Retry transient USB bulk timeouts (e.g. while camera constructor executes)
            }
        }
        if (raw.isEmpty() && lastError != null) {
            throw IOException(
                "Timed out reading 12-byte Senser header after 4 attempts: ${lastError.message}",
                lastError,
            )
        }
        if (raw.size != SonyUsbConstants.SENSER_HEADER_SIZE) {
            throw IOException("Expected 12-byte Senser header, got ${raw.size} bytes.")
        }
        val bb = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN)
        val size = bb.int
        val pfunc = bb.short.toInt() and 0xFFFF
        val seq = bb.short.toInt() and 0xFFFF
        val response = raw[11].toInt() and 0xFF
        return intArrayOf(size, pfunc, seq, response)
    }

    private fun readServiceAnswer(
        expectedSeq: Int,
        headerTimeoutMs: Int = SonyUsbConstants.DEFAULT_TIMEOUT_MS,
    ): Pair<Int, ByteArray> {
        val out = ByteArrayOutputStream()
        var total: Int? = null
        var lastResponse: Int
        while (true) {
            val hdr = readHeader(if (total == null) headerTimeoutMs else SonyUsbConstants.DEFAULT_TIMEOUT_MS)
            val size = decodeServiceAnswerSize(hdr[0])
            val seq = hdr[2]
            lastResponse = hdr[3]
            if (seq != expectedSeq) {
                throw IOException("Senser sequence mismatch: got $seq, expected $expectedSeq")
            }
            val totalBytes = total ?: size.also { total = it }
            val remaining = totalBytes - out.size()
            val part = minOf(remaining, SonyUsbConstants.SENSER_PART_MAX)
            var got = 0
            var emptyReads = 0
            while (got < part) {
                val want = minOf(part - got, 0x8000)
                val alignedAsk =
                    ((want + SonyUsbConstants.USB_PACKET_SIZE - 1) / SonyUsbConstants.USB_PACKET_SIZE) *
                        SonyUsbConstants.USB_PACKET_SIZE
                val chunk = handle.readBulk(alignedAsk)
                if (chunk.isEmpty()) {
                    emptyReads++
                    if (emptyReads > 4) {
                        throw IOException("Senser answer stalled at ${out.size() + got} / $totalBytes bytes")
                    }
                    continue
                }
                if (chunk.size > want) {
                    throw IOException("Senser answer overran part by ${chunk.size - want} bytes")
                }
                emptyReads = 0
                out.write(chunk)
                got += chunk.size
            }
            if (out.size() >= totalBytes) {
                return lastResponse to out.toByteArray()
            }
        }
    }

    private fun sendAdjustCommand(
        code: Int,
        body: ByteArray,
        replyTimeoutMs: Int = SonyUsbConstants.DEFAULT_TIMEOUT_MS,
    ): JiritsuReply {
        val payload = ByteBuffer.allocate(4 + body.size).order(ByteOrder.LITTLE_ENDIAN)
        payload.putShort(SonyUsbConstants.CATEGORY_JIRITSU.toShort())
        payload.putShort(code.toShort())
        payload.put(body)
        val fullBody = payload.array()

        val seq = sequence
        val header = ByteBuffer.allocate(SonyUsbConstants.SENSER_HEADER_SIZE).order(ByteOrder.LITTLE_ENDIAN)
        header.putInt(fullBody.size)
        header.putShort(SonyUsbConstants.PFUNC_ADJUST.toShort())
        header.putShort(seq.toShort())
        header.put(0) // version
        header.put(0) // miconType
        header.put(0) // offsetType
        header.put(0) // response

        val packet = ByteArray(header.capacity() + fullBody.size)
        System.arraycopy(header.array(), 0, packet, 0, header.capacity())
        System.arraycopy(fullBody, 0, packet, header.capacity(), fullBody.size)

        handle.writeBulk(packet)
        val (respCode, rawOut) = readServiceAnswer(seq, replyTimeoutMs)
        sequence++
        if (respCode != 0) {
            throw IOException("PFUNC_ADJUST response error: $respCode")
        }
        if (rawOut.size < 4) {
            throw IOException("Truncated Jiritsu status reply (${rawOut.size} bytes)")
        }
        val status = ByteBuffer.wrap(rawOut, 0, 4).order(ByteOrder.LITTLE_ENDIAN).int
        val data = if (rawOut.size > 4) rawOut.copyOfRange(4, rawOut.size) else ByteArray(0)
        return JiritsuReply(status = status, payload = data)
    }

    fun selectPath(path: String) {
        SonyUsbIdentityGate.verifyServiceDeviceId(handle.device.vendorId, handle.device.productId)
        if (path !in SonyUsbConstants.ALLOWED_PATHS) {
            throw GuardRefusalException("Path '$path' is outside the strict read-only identity + volatile path allowlist.")
        }
        val ascii = path.toByteArray(Charsets.US_ASCII)
        val body = ByteArray(1 + ascii.size)
        body[0] = 0x00
        System.arraycopy(ascii, 0, body, 1, ascii.size)
        val reply = sendAdjustCommand(SonyUsbConstants.CMD_SET_FILE_PATH, body)
        if (reply.status != SonyUsbConstants.ST_OK) {
            throw IOException("SET_FILE_PATH($path) failed: 0x${reply.status.toString(16)}")
        }
        selectedPath = path
    }

    fun getFile(path: String): Pair<Boolean, ByteArray> {
        selectPath(path)
        selectedPath = null
        val reply = sendAdjustCommand(SonyUsbConstants.CMD_GET_FILE2, byteArrayOf(0x00, 0xFF.toByte(), 0x00))
        return when (reply.status) {
            SonyUsbConstants.ST_OK -> true to reply.payload
            SonyUsbConstants.ST_NO_FILE -> false to ByteArray(0)
            else -> throw IOException("GET_FILE2($path) failed: 0x${reply.status.toString(16)}")
        }
    }

    /**
     * Mandatory read-only 5-partition ILCE-7CM2 Ver. 2.01 (32014_05.2025101101) identity gate.
     * Must succeed before ANY SET_FILE2 staging or FILE_DELETE2 cleanup is permitted.
     */
    fun verifyCameraIdentity(): CameraIdentityReport {
        SonyUsbIdentityGate.verifyServiceDeviceId(handle.device.vendorId, handle.device.productId)
        identityVerified = false
        val report = SonyUsbIdentityGate.verifyAllPartitions(
            readFile = { path -> getFile(path) },
        )
        identityVerified = report.verified
        return report
    }

    fun deleteFile(path: String, allowResultDelete: Boolean = false) {
        SonyUsbIdentityGate.verifyServiceDeviceId(handle.device.vendorId, handle.device.productId)
        if (!identityVerified) {
            throw GuardRefusalException(
                "IDENTITY REFUSED: 5-partition Ver. 2.01 camera identity gate must pass before FILE_DELETE2 on '$path'."
            )
        }
        if (path != SonyUsbConstants.PATH_LIB_JIT && !(allowResultDelete && path == SonyUsbConstants.PATH_RESULT)) {
            throw GuardRefusalException("FILE_DELETE2 refused for path '$path'.")
        }
        selectPath(path)
        selectedPath = null
        val reply = sendAdjustCommand(SonyUsbConstants.CMD_FILE_DELETE2, byteArrayOf(0x00, 0xFF.toByte()))
        if (reply.status != SonyUsbConstants.ST_OK) {
            throw IOException("FILE_DELETE2($path) failed: 0x${reply.status.toString(16)}")
        }
    }

    /**
     * Verifies 5-partition camera identity + SHA-256 + max size guard BEFORE transferring
     * a pinned .so into /tmp/jiritsu/libJit.so.
     */
    fun writePinnedLibrary(libBytes: ByteArray, expectedSha256: String): Int {
        SonyUsbIdentityGate.verifyServiceDeviceId(handle.device.vendorId, handle.device.productId)
        if (!identityVerified) {
            throw GuardRefusalException(
                "IDENTITY REFUSED: 5-partition Ver. 2.01 camera identity gate must pass before SET_FILE2."
            )
        }
        if (libBytes.isEmpty() || libBytes.size > SonyUsbConstants.MAX_LIBRARY_BYTES) {
            throw GuardRefusalException(
                "Library size ${libBytes.size} outside 1..${SonyUsbConstants.MAX_LIBRARY_BYTES} bytes."
            )
        }
        val actualSha = PinManifest.sha256Hex(libBytes)
        if (!actualSha.equals(expectedSha256, ignoreCase = true)) {
            throw GuardRefusalException(
                "SHA-256 mismatch before USB write! expected=$expectedSha256 actual=$actualSha"
            )
        }
        selectPath(SonyUsbConstants.PATH_LIB_JIT)
        selectedPath = null
        val body = ByteArray(3 + libBytes.size)
        body[0] = 0x00
        body[1] = 0xFF.toByte()
        body[2] = 0x00
        System.arraycopy(libBytes, 0, body, 3, libBytes.size)
        val reply = sendAdjustCommand(
            SonyUsbConstants.CMD_SET_FILE2,
            body,
            replyTimeoutMs = SonyUsbConstants.SET_FILE2_TIMEOUT_MS,
        )
        return reply.status
    }

    /**
     * Executes all selected steps in ONE USB service session, enforcing pre-flight checks,
     * pre-send SHA-256 pinning, guaranteed libJit.so deletion, and result verification.
     */
    fun runOneSession(
        steps: List<StepDescriptor>,
        loadBytes: (StepDescriptor) -> ByteArray,
        manifest: PinManifest,
        onLog: (String) -> Unit,
        onStepProgress: (Int, Int, String) -> Unit,
    ): Int {
        var clearResultSha: String? = null
        val knownHashes = manifest.allKnownHashes()
        var completedSteps = 0

        for ((idx, step) in steps.withIndex()) {
            val stepNum = idx + 1
            onStepProgress(stepNum, steps.size, step.design)
            onLog("=== Step $stepNum / ${steps.size}: L${step.level} ${step.design} ===")

            val expectedSha = manifest.expectedSha256(step)
                ?: throw GuardRefusalException("No SHA-256 pin in pins.json for ${step.pinKey}")
            val libBytes = loadBytes(step)

            // 1. Mandatory read-only 5-partition ILCE-7CM2 Ver. 2.01 (32014_05.2025101101) identity gate
            //    Runs BEFORE any leftover libJit.so FILE_DELETE2, result FILE_DELETE2, or SET_FILE2.
            val identity = verifyCameraIdentity()
            if (stepNum == 1) {
                onLog(
                    "PASS  5-partition identity gate: ${identity.model} Ver. ${identity.firmware} " +
                        "build=${identity.buildId} chassis=${identity.chassis} " +
                        "(${identity.probes.size}/5 matched, 0 writes)."
                )
            }

            // 2. Ensure /tmp/jiritsu/libJit.so is absent (or delete ONLY if hash is in known kit pins)
            val (hasLeftover, leftoverBytes) = getFile(SonyUsbConstants.PATH_LIB_JIT)
            if (hasLeftover) {
                val leftSha = PinManifest.sha256Hex(leftoverBytes)
                if (leftSha in knownHashes) {
                    onLog("Cleaning leftover known kit library (${leftSha.take(12)}...)...")
                    cleanupStagedLibraryOrThrow(
                        deleteFn = { deleteFile(SonyUsbConstants.PATH_LIB_JIT) },
                        checkPresentFn = { getFile(SonyUsbConstants.PATH_LIB_JIT).first },
                        stepLabel = "pre-step $stepNum leftover cleanup",
                    )
                } else {
                    throw GuardRefusalException(
                        "Unknown /tmp/jiritsu/libJit.so present on camera (SHA-256=$leftSha). Left untouched."
                    )
                }
            }

            // 3. Ensure RAM result file is absent (or matches previous step's saved SHA)
            val (hasRes, oldResBytes) = getFile(SonyUsbConstants.PATH_RESULT)
            if (hasRes) {
                val oldSha = PinManifest.sha256Hex(oldResBytes)
                if (clearResultSha != null && oldSha == clearResultSha) {
                    deleteFile(SonyUsbConstants.PATH_RESULT, allowResultDelete = true)
                    val (stillHasRes, _) = getFile(SonyUsbConstants.PATH_RESULT)
                    if (stillHasRes) {
                        throw IOException(
                            "Previous readcheck_result.txt remained present after FILE_DELETE2 (not ST_NO_FILE)."
                        )
                    }
                } else {
                    throw IOException("Stale readcheck_result.txt on camera RAM disk. Cold-boot camera first.")
                }
            }

            // 4. Busy lockfile check
            val (busy, _) = getFile(SonyUsbConstants.PATH_BUSY)
            if (busy) {
                throw IOException("/tmp/jbusy exists on camera. Stopping cleanly.")
            }

            // 5. Write & load pinned library, then ALWAYS delete /tmp/jiritsu/libJit.so
            //    and FAIL CLOSED if delete fails or post-delete does not confirm ST_NO_FILE.
            var writeStatus = SonyUsbConstants.ST_LOAD_FAILED
            var uploadError: Throwable? = null
            try {
                onLog("Verified SHA-256 ${expectedSha.take(12)}... (${libBytes.size} B) — uploading...")
                writeStatus = writePinnedLibrary(libBytes, expectedSha)
                onLog("SET_FILE2 status: 0x${writeStatus.toString(16)}")
            } catch (t: Throwable) {
                uploadError = t
            } finally {
                cleanupStagedLibraryOrThrow(
                    deleteFn = { deleteFile(SonyUsbConstants.PATH_LIB_JIT) },
                    checkPresentFn = { getFile(SonyUsbConstants.PATH_LIB_JIT).first },
                    stepLabel = "step $stepNum (${step.design})",
                    primaryError = uploadError,
                )
            }
            val err = uploadError
            if (err != null) {
                throw err
            }
            if (writeStatus != SonyUsbConstants.ST_OK) {
                throw IOException(
                    "Step $stepNum (${step.design}) SET_FILE2 failed with status 0x${writeStatus.toString(16)}. " +
                        "Stopping session; cold-boot camera before recording."
                )
            }

            // 6. Read volatile result & verify completion against ct6_level1_run.py format
            val (foundResult, resultBytes) = getFile(SonyUsbConstants.PATH_RESULT)
            if (!foundResult || resultBytes.isEmpty()) {
                throw IOException("Step $stepNum (${step.design}) produced no result file (write=0x${writeStatus.toString(16)}).")
            }
            val resultText = String(resultBytes, Charsets.ISO_8859_1)
            clearResultSha = PinManifest.sha256Hex(resultBytes)

            val verdict = evaluateReadcheckResult(resultText, step.level)
            if (verdict.undoIncomplete) {
                throw IOException(
                    "CRITICAL: Step $stepNum (${step.design}) reported UNDO INCOMPLETE. " +
                        "Cold-boot the camera immediately (battery out 10-15s) before anything else."
                )
            }
            if (!verdict.ok) {
                throw IOException(
                    "Step $stepNum (${step.design}) did not succeed (${verdict.reason}). " +
                        "Stopping session; cold-boot camera before recording."
                )
            }
            completedSteps++
            onLog("PASS Step $stepNum (${step.design}): ${verdict.reason}.")
        }
        onLog("ALL $completedSteps STEPS APPLIED CLEANLY IN ONE USB-C OTG SESSION!")
        return completedSteps
    }

    data class ReadcheckVerdict(
        val ok: Boolean,
        val undoIncomplete: Boolean,
        val reason: String,
    )

    companion object {
        private val FOOTER_REGEX = Regex("\\n(== done, bytes written before this line: )(0|[1-9]\\d*)\\n\\z")

        internal fun decodeServiceAnswerSize(rawSizeInt: Int): Int {
            val unsignedSize = rawSizeInt.toUInt()
            if (unsignedSize > SonyUsbConstants.MAX_SERVICE_READ_BYTES.toUInt()) {
                throw IOException(
                    "Senser reply size $unsignedSize bytes exceeds safe maximum " +
                        "(${SonyUsbConstants.MAX_SERVICE_READ_BYTES} bytes)."
                )
            }
            return unsignedSize.toInt()
        }

        internal fun cleanupStagedLibraryOrThrow(
            deleteFn: () -> Unit,
            checkPresentFn: () -> Boolean,
            stepLabel: String,
            primaryError: Throwable? = null,
        ) {
            var cleanupFailure: IOException? = null
            try {
                deleteFn()
            } catch (e: Throwable) {
                cleanupFailure = IOException(
                    "CRITICAL: Failed to delete ${SonyUsbConstants.PATH_LIB_JIT} after $stepLabel " +
                        "(${e.message ?: e.javaClass.simpleName}). " +
                        "Cold-boot the camera immediately (battery out 10-15s).",
                    e,
                )
            }
            if (cleanupFailure == null) {
                val stillPresent = try {
                    checkPresentFn()
                } catch (e: Throwable) {
                    cleanupFailure = IOException(
                        "CRITICAL: Unable to verify ${SonyUsbConstants.PATH_LIB_JIT} removal (ST_NO_FILE) " +
                            "after $stepLabel (${e.message ?: e.javaClass.simpleName}). " +
                            "Cold-boot the camera immediately (battery out 10-15s).",
                        e,
                    )
                    true
                }
                if (cleanupFailure == null && stillPresent) {
                    cleanupFailure = IOException(
                        "CRITICAL: ${SonyUsbConstants.PATH_LIB_JIT} still present after FILE_DELETE2 on $stepLabel " +
                            "(did not confirm ST_NO_FILE). Cold-boot the camera immediately (battery out 10-15s)."
                    )
                }
            }
            val failure = cleanupFailure
            if (failure != null) {
                if (primaryError != null) {
                    failure.addSuppressed(primaryError)
                }
                throw failure
            }
        }

        /**
         * Strictly mirrors ct6_level1_run.py check_result() verdict rules:
         *  - Must start with `readcheck 1 level <L>\n`
         *  - Must end with `== done, bytes written before this line: <N>\n`
         *  - Slices from `\n== level <L>:` so Level 1 `/proc/driver/pcie/<N>`'s stock
         *    `!! read failed -21` lines never false-fail real a7C II runs
         *  - Active level section must NOT contain `UNDO INCOMPLETE`, `UNDO_INCOMPLETE`,
         *    `\nNOT DONE:`, or `\n!! ` / `: !! `
         *  - Active level section must contain case-sensitive line-anchored `\nDONE: `
         *    or `\nNOTHING TO DO: `
         */
        private val FAIL_WORD_REGEX = Regex("\\bFAIL\\b")

        fun evaluateReadcheckResult(resultText: String, expectedLevel: Int): ReadcheckVerdict {
            // Scan FULL raw resultText for UNDO INCOMPLETE / NOT DONE so pre-section failures never bypass.
            val undoIncomplete =
                resultText.contains("UNDO INCOMPLETE") || resultText.contains("UNDO_INCOMPLETE")
            if (undoIncomplete) {
                return ReadcheckVerdict(ok = false, undoIncomplete = true, reason = "UNDO INCOMPLETE")
            }
            if (resultText.startsWith("NOT DONE:") || resultText.contains("\nNOT DONE:")) {
                return ReadcheckVerdict(ok = false, undoIncomplete = false, reason = "NOT DONE (rolled back)")
            }
            if (!resultText.startsWith("readcheck 1 level $expectedLevel\n")) {
                return ReadcheckVerdict(ok = false, undoIncomplete = false, reason = "missing/mismatched header")
            }
            val footerMatch = FOOTER_REGEX.find(resultText)
                ?: return ReadcheckVerdict(ok = false, undoIncomplete = false, reason = "incomplete result footer")
            val footerLineStart = footerMatch.range.first + 1
            val digitsGroup = footerMatch.groups[2]
                ?: return ReadcheckVerdict(ok = false, undoIncomplete = false, reason = "incomplete result footer")
            val digitsOffset = digitsGroup.range.first
            val declaredBytes = digitsGroup.value.toIntOrNull()
            if (declaredBytes == null || declaredBytes != digitsOffset) {
                return ReadcheckVerdict(
                    ok = false,
                    undoIncomplete = false,
                    reason = "completion trailer byte count mismatch ($declaredBytes != $digitsOffset)",
                )
            }
            val levelMarker = "\n== level $expectedLevel:"
            val levelIdx = resultText.indexOf(levelMarker)
            if (levelIdx < 0 || levelIdx >= footerLineStart) {
                return ReadcheckVerdict(
                    ok = false,
                    undoIncomplete = false,
                    reason = "missing level $expectedLevel section header",
                )
            }
            val activeSection = resultText.substring(levelIdx, footerLineStart)
            if (activeSection.contains("\n!! ") || activeSection.contains(": !! ")) {
                return ReadcheckVerdict(ok = false, undoIncomplete = false, reason = "problem/refusal reported (!!)")
            }
            if (FAIL_WORD_REGEX.containsMatchIn(activeSection)) {
                return ReadcheckVerdict(ok = false, undoIncomplete = false, reason = "FAIL reported in readcheck_result.txt")
            }
            return when {
                activeSection.contains("\nDONE: ") ->
                    ReadcheckVerdict(ok = true, undoIncomplete = false, reason = "DONE")
                activeSection.contains("\nNOTHING TO DO: ") ->
                    ReadcheckVerdict(ok = true, undoIncomplete = false, reason = "NOTHING TO DO")
                else ->
                    ReadcheckVerdict(ok = false, undoIncomplete = false, reason = "no DONE / NOTHING TO DO verdict line")
            }
        }
    }
}

object SonyUsbDiscovery {
    fun classifyPid(productId: Int): CameraUsbMode = when {
        productId in SonyUsbConstants.SERVICE_PIDS -> CameraUsbMode.SERVICE_MODE
        productId == SonyUsbConstants.PID_A7CII_MSC -> CameraUsbMode.MASS_STORAGE
        productId == SonyUsbConstants.PID_STUCK_SERVICE -> CameraUsbMode.STUCK_SERVICE
        else -> CameraUsbMode.OTHER_SONY
    }

    fun scan(usbManager: UsbManager): UsbCameraInfo {
        val devices = usbManager.deviceList.values.filter { it.vendorId == SonyUsbConstants.SONY_VID }
        val service = devices.firstOrNull { it.productId in SonyUsbConstants.SERVICE_PIDS }
        if (service != null) {
            return UsbCameraInfo(service, CameraUsbMode.SERVICE_MODE, usbManager.hasPermission(service))
        }
        val msc = devices.firstOrNull { it.productId == SonyUsbConstants.PID_A7CII_MSC }
        if (msc != null) {
            return UsbCameraInfo(msc, CameraUsbMode.MASS_STORAGE, usbManager.hasPermission(msc))
        }
        val stuck = devices.firstOrNull { it.productId == SonyUsbConstants.PID_STUCK_SERVICE }
        if (stuck != null) {
            return UsbCameraInfo(stuck, CameraUsbMode.STUCK_SERVICE, usbManager.hasPermission(stuck))
        }
        val other = devices.firstOrNull()
        if (other != null) {
            return UsbCameraInfo(other, CameraUsbMode.OTHER_SONY, usbManager.hasPermission(other))
        }
        return UsbCameraInfo(null, CameraUsbMode.DISCONNECTED, false)
    }

    @Suppress("unused")
    fun sha256(bytes: ByteArray): ByteArray = MessageDigest.getInstance("SHA-256").digest(bytes)
}
