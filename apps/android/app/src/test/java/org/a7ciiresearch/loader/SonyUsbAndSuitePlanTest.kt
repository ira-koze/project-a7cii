package org.a7ciiresearch.loader

import org.a7ciiresearch.loader.model.ModuleToggle
import org.a7ciiresearch.loader.model.PinManifest
import org.a7ciiresearch.loader.model.SuiteMode
import org.a7ciiresearch.loader.model.SuitePlan
import org.a7ciiresearch.loader.model.TvFamily
import org.a7ciiresearch.loader.usb.CameraUsbMode
import org.a7ciiresearch.loader.usb.GuardRefusalException
import org.a7ciiresearch.loader.usb.IdentityProbe
import org.a7ciiresearch.loader.usb.SenserServiceClient
import org.a7ciiresearch.loader.usb.SonyUsbConstants
import org.a7ciiresearch.loader.usb.SonyUsbDiscovery
import org.a7ciiresearch.loader.usb.SonyUsbIdentityGate
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import java.io.IOException

/**
 * Pure-JVM unit tests for Sony USB transport verdicts & Wave 44 (v46.0) SuitePlan parity.
 */
class SonyUsbAndSuitePlanTest {

    private fun withExactCt6Trailer(body: String): String {
        val lead = "== done, bytes written before this line: "
        return body + lead + (body.length + lead.length) + "\n"
    }

    @Test
    fun evaluateReadcheckIgnoresLevel1PcieErrorsBeforeActiveLevel() {
        val pcieNoise = (0..9).joinToString("") { i ->
            "== file /proc/driver/pcie/$i\n\n!! read failed -21\n\n== end 0 bytes\n"
        }
        val body = withExactCt6Trailer(
            "readcheck 1 level 13\n" +
                "euid 0\n" +
                "== dir /proc/driver/pcie\nentries 10\n" +
                pcieNoise +
                "== level 13: apply the four memory-manager words of dmmwb4688_c2_v1\n" +
                "pass 1: read every site; nothing is written unless all are as expected\n" +
                "site 0x02582324: as expected\n" +
                "pass 2: write, and read each site back\n" +
                "site 0x02582324: written and read back\n" +
                "DONE: all four sites hold the target bytes (apply)\n" +
                "buffer released\n"
        )

        val verdict = SenserServiceClient.evaluateReadcheckResult(body, expectedLevel = 13)
        assertTrue("Expected DONE verdict despite Level 1 pcie !! lines, got: $verdict", verdict.ok)
        assertFalse(verdict.undoIncomplete)
        assertEquals("DONE", verdict.reason)
    }

    @Test
    fun evaluateReadcheckRejectsProblemInsideActiveLevelSection() {
        val body = withExactCt6Trailer(
            "readcheck 1 level 16\n" +
                "== level 16: apply the words of og_multi_cp_w15_c2_v1\n" +
                "!! guard mismatch at 0x004d43b0; nothing is written\n"
        )

        val verdict = SenserServiceClient.evaluateReadcheckResult(body, expectedLevel = 16)
        assertFalse(verdict.ok)
        assertFalse(verdict.undoIncomplete)
    }

    @Test
    fun evaluateReadcheckAcceptsNothingToDoAndDetectsPreSectionAndTrailerBypasses() {
        val idempotent = withExactCt6Trailer(
            "readcheck 1 level 19\n" +
                "!! read failed -21\n" +
                "== level 19: apply the main-processor sites of shutter_dial_c2_v22\n" +
                "NOTHING TO DO: every site already holds the target bytes\n"
        )
        val okVerdict = SenserServiceClient.evaluateReadcheckResult(idempotent, expectedLevel = 19)
        assertTrue(okVerdict.ok)
        assertEquals("NOTHING TO DO", okVerdict.reason)

        val brokenUndo =
            "readcheck 1 level 16\n" +
                "== level 16: apply the words of outsz2560_safe_c2_v3\n" +
                "!! UNDO INCOMPLETE: write-back failed\n"
        val undoVerdict = SenserServiceClient.evaluateReadcheckResult(brokenUndo, expectedLevel = 16)
        assertFalse(undoVerdict.ok)
        assertTrue(undoVerdict.undoIncomplete)

        // Pre-section UNDO INCOMPLETE & NOT DONE before == level <L>: MUST still fail closed (NEW-1b)
        val preUndo = withExactCt6Trailer(
            "readcheck 1 level 16\n" +
                "!! UNDO INCOMPLETE before level marker\n" +
                "== level 16: apply\n" +
                "DONE: forged\n"
        )
        val preUndoVerdict = SenserServiceClient.evaluateReadcheckResult(preUndo, expectedLevel = 16)
        assertFalse(preUndoVerdict.ok)
        assertTrue(preUndoVerdict.undoIncomplete)

        val preNotDone = withExactCt6Trailer(
            "readcheck 1 level 16\n" +
                "NOT DONE: rolled back before section\n" +
                "== level 16: apply\n" +
                "DONE: forged\n"
        )
        val preNotDoneVerdict = SenserServiceClient.evaluateReadcheckResult(preNotDone, expectedLevel = 16)
        assertFalse(preNotDoneVerdict.ok)

        // Wrong trailer byte count MUST fail closed (NEW-1c)
        val badByteCount =
            "readcheck 1 level 16\n" +
                "== level 16: apply\n" +
                "DONE: ok\n" +
                "== done, bytes written before this line: 999999\n"
        val badCountVerdict = SenserServiceClient.evaluateReadcheckResult(badByteCount, expectedLevel = 16)
        assertFalse(badCountVerdict.ok)
        assertTrue(badCountVerdict.reason.contains("byte count mismatch"))
    }

    @Test
    fun usbDiscoveryClassifiesStuckService096FAndRejectsLegacy02A9() {
        assertEquals(CameraUsbMode.SERVICE_MODE, SonyUsbDiscovery.classifyPid(SonyUsbConstants.PID_SENSER_MODERN))
        assertEquals(CameraUsbMode.MASS_STORAGE, SonyUsbDiscovery.classifyPid(SonyUsbConstants.PID_A7CII_MSC))
        assertEquals(CameraUsbMode.STUCK_SERVICE, SonyUsbDiscovery.classifyPid(SonyUsbConstants.PID_STUCK_SERVICE))
        assertEquals(CameraUsbMode.OTHER_SONY, SonyUsbDiscovery.classifyPid(SonyUsbConstants.PID_SENSER_LEGACY))
    }

    @Test
    fun usbTimeoutsProvideSafeHeadroomForSlowModules() {
        assertTrue(SonyUsbConstants.DEFAULT_TIMEOUT_MS >= 15_000)
        assertTrue(SonyUsbConstants.SET_FILE2_TIMEOUT_MS >= 30_000)
    }

    @Test
    fun usbPidGatesEnforceExactA7ciiMscAndStrict0336ServiceMode() {
        assertEquals(setOf(SonyUsbConstants.PID_SENSER_MODERN), SonyUsbConstants.SERVICE_PIDS)
        assertFalse(SonyUsbConstants.PID_SENSER_LEGACY in SonyUsbConstants.SERVICE_PIDS)

        // Exact ILCE-7CM2 MSC (054C:0E8A) and Service (054C:0336) pass
        SonyUsbIdentityGate.verifyMscDeviceId(SonyUsbConstants.SONY_VID, SonyUsbConstants.PID_A7CII_MSC)
        SonyUsbIdentityGate.verifyServiceDeviceId(SonyUsbConstants.SONY_VID, SonyUsbConstants.PID_SENSER_MODERN)
        SonyUsbIdentityGate.verifyStartSenserDeviceId(SonyUsbConstants.SONY_VID, SonyUsbConstants.PID_A7CII_MSC)
        SonyUsbIdentityGate.verifyStartSenserDeviceId(SonyUsbConstants.SONY_VID, SonyUsbConstants.PID_SENSER_MODERN)

        // Wrong MSC VID:PID (A7 IV 0DF3, a7CR 0E8B, a6700 0E7B, FX3 0D9A, Service 0336, non-Sony) refused
        for ((vid, pid) in listOf(
            0x054C to 0x0DF3,
            0x054C to 0x0E8B,
            0x054C to 0x0E7B,
            0x054C to 0x0D9A,
            0x054C to 0x0336,
            0x1234 to 0x0E8A,
        )) {
            try {
                SonyUsbIdentityGate.verifyMscDeviceId(vid, pid)
                fail("Expected MSC gate refusal for %04X:%04X".format(vid, pid))
            } catch (e: GuardRefusalException) {
                assertTrue(e.message!!.contains("IDENTITY REFUSED"))
            }
        }

        // Legacy Service PID 0x02A9 and non-0336 devices refused
        for ((vid, pid) in listOf(
            0x054C to SonyUsbConstants.PID_SENSER_LEGACY,
            0x054C to SonyUsbConstants.PID_A7CII_MSC,
            0x054C to 0x096F,
            0x1234 to SonyUsbConstants.PID_SENSER_MODERN,
        )) {
            try {
                SonyUsbIdentityGate.verifyServiceDeviceId(vid, pid)
                fail("Expected Service gate refusal for %04X:%04X".format(vid, pid))
            } catch (e: GuardRefusalException) {
                assertTrue(e.message!!.contains("IDENTITY REFUSED"))
            }
        }

        try {
            SonyUsbIdentityGate.verifyStartSenserDeviceId(0x054C, SonyUsbConstants.PID_SENSER_LEGACY)
            fail("Expected START_SENSER refusal for legacy 0x02A9")
        } catch (e: GuardRefusalException) {
            assertTrue(e.message!!.contains("IDENTITY REFUSED"))
        }
    }

    @Test
    fun fivePartitionVer201IdentityGateMatchesExactPinsAndRefusesAnyMismatchOrMissingFile() {
        // Verify all 5 Ver. 2.01 probes are present, pinned, and allowlisted read-only
        assertEquals(5, SonyUsbIdentityGate.IDENTITY_PROBES.size)
        assertEquals(
            listOf(
                SonyUsbConstants.PATH_DEVICE_INFO to 517,
                SonyUsbConstants.PATH_VERSION_TXT to 19,
                SonyUsbConstants.PATH_CHASSIS to 18,
                SonyUsbConstants.PATH_LAYOUT_MENU to 3636,
                SonyUsbConstants.PATH_DMM_CFG to 43508,
            ),
            SonyUsbIdentityGate.IDENTITY_PROBES.map { it.wirePath to it.expectedLen },
        )
        for (probe in SonyUsbIdentityGate.IDENTITY_PROBES) {
            assertTrue(probe.wirePath in SonyUsbConstants.IDENTITY_PATHS)
            assertTrue(probe.wirePath in SonyUsbConstants.ALLOWED_PATHS)
        }

        // Clean-room synthetic 5-partition fixture (zero Sony binary blobs)
        val baseFiles = linkedMapOf(
            SonyUsbConstants.PATH_DEVICE_INFO to "<plist>synthetic-shared-device-info</plist>".toByteArray(Charsets.US_ASCII),
            SonyUsbConstants.PATH_VERSION_TXT to SonyUsbConstants.EXPECTED_BUILD_ID.toByteArray(Charsets.US_ASCII),
            SonyUsbConstants.PATH_CHASSIS to "${SonyUsbConstants.EXPECTED_CHASSIS}\n".toByteArray(Charsets.US_ASCII),
            SonyUsbConstants.PATH_LAYOUT_MENU to "SYNTH_N15_LAYOUT_201_".repeat(16).toByteArray(Charsets.US_ASCII),
            SonyUsbConstants.PATH_DMM_CFG to "SYNTH_N8_DMMCFG_201__".repeat(32).toByteArray(Charsets.US_ASCII),
        )
        val synthProbes = SonyUsbIdentityGate.IDENTITY_PROBES.map { p ->
            val data = baseFiles.getValue(p.wirePath)
            IdentityProbe(
                name = p.name,
                wirePath = p.wirePath,
                expectedLen = data.size,
                expectedSha256 = SonyUsbIdentityGate.sha256Hex(data),
                partition = p.partition,
                expectedAscii = p.expectedAscii,
            )
        }

        // Public verifyAllPartitions MUST lock to canonical Ver. 2.01 digests and refuse custom/forged probes!
        try {
            SonyUsbIdentityGate.verifyAllPartitions(
                readFile = { path -> baseFiles[path]?.let { true to it } ?: (false to ByteArray(0)) },
                probes = synthProbes,
            )
            fail("Expected public verifyAllPartitions to refuse non-canonical/synthetic probes")
        } catch (e: GuardRefusalException) {
            assertTrue(e.message!!.contains("IDENTITY REFUSED"))
        }

        // Internal unit-test hook verifies clean-room 5-partition matrix while preserving canonical paths & stamps
        val okReport = SonyUsbIdentityGate.verifyAllPartitionsForUnitTest(
            readFile = { path -> baseFiles[path]?.let { true to it } ?: (false to ByteArray(0)) },
            testProbes = synthProbes,
        )
        assertTrue(okReport.verified)
        assertEquals(SonyUsbConstants.EXPECTED_MODEL, okReport.model)
        assertEquals(SonyUsbConstants.EXPECTED_FIRMWARE, okReport.firmware)
        assertEquals(SonyUsbConstants.EXPECTED_BUILD_ID, okReport.buildId)
        assertEquals(SonyUsbConstants.EXPECTED_CHASSIS, okReport.chassis)
        assertEquals(5, okReport.probes.size)

        // Wrong or missing file on ANY partition must refuse even when DeviceInfo.xml matches
        val badCases = listOf(
            SonyUsbConstants.PATH_VERSION_TXT to "32014_04.2024090101".toByteArray(Charsets.US_ASCII),
            SonyUsbConstants.PATH_VERSION_TXT to "32014_05.2025092301".toByteArray(Charsets.US_ASCII),
            SonyUsbConstants.PATH_VERSION_TXT to null,
            SonyUsbConstants.PATH_CHASSIS to "CXD90056+CXD90058\n".toByteArray(Charsets.US_ASCII),
            SonyUsbConstants.PATH_CHASSIS to null,
            SonyUsbConstants.PATH_LAYOUT_MENU to "OTHER_MODEL_LAYOUT".repeat(10).toByteArray(Charsets.US_ASCII),
            SonyUsbConstants.PATH_LAYOUT_MENU to null,
            SonyUsbConstants.PATH_DMM_CFG to "A7CR_61MP_DMMCFG__".repeat(32).toByteArray(Charsets.US_ASCII),
            SonyUsbConstants.PATH_DMM_CFG to null,
            SonyUsbConstants.PATH_DEVICE_INFO to null,
        )
        for ((badPath, badBytes) in badCases) {
            val mutated = LinkedHashMap(baseFiles)
            if (badBytes == null) mutated.remove(badPath) else mutated[badPath] = badBytes
            try {
                SonyUsbIdentityGate.verifyAllPartitionsForUnitTest(
                    readFile = { path -> mutated[path]?.let { true to it } ?: (false to ByteArray(0)) },
                    testProbes = synthProbes,
                )
                fail("Expected 5-partition refusal when $badPath is mutated/missing")
            } catch (e: GuardRefusalException) {
                assertTrue(e.message!!.contains("IDENTITY REFUSED"))
            }
        }
    }

    @Test
    fun wave30FlagshipStepCountsAnd37ModuleToggles() {
        assertEquals("47.1", SuitePlan.APP_VERSION)
        assertEquals(45, ModuleToggle.entries.size)
        assertEquals("--no-rec-mag", ModuleToggle.REC_MAG.cliFlag)
        assertEquals("--no-film-fx-live", ModuleToggle.FILM_FX_LIVE.cliFlag)
        assertEquals("--no-motion-lab", ModuleToggle.MOTION_LAB.cliFlag)
        assertEquals("--no-raw-stack", ModuleToggle.RAW_STACK.cliFlag)
        assertEquals("--no-ghost-overlay", ModuleToggle.GHOST_OVERLAY.cliFlag)
        assertEquals("--no-cinema-textures", ModuleToggle.CINEMA_TEXTURES.cliFlag)
        assertEquals("--no-astro-macro", ModuleToggle.ASTRO_MACRO_LAB.cliFlag)
        assertFalse(ModuleToggle.MOTION_LAB.openGateOnly)
        assertEquals(1, ModuleToggle.MOTION_LAB.stepWeight)
        assertFalse(ModuleToggle.RAW_STACK.openGateOnly)
        assertEquals(1, ModuleToggle.RAW_STACK.stepWeight)
        assertFalse(ModuleToggle.GHOST_OVERLAY.openGateOnly)
        assertEquals(1, ModuleToggle.GHOST_OVERLAY.stepWeight)

        // Flagship NTSC (--mode multi --lab-ff60p-2f): 53 steps Wake-Heal ON, 52 OFF, 54 --imola-master, 56 --imola-master --bt-mic, 55 --af-spot --no-wake-heal
        val ntscOn = SuitePlan(mode = SuiteMode.OG_MULTI, labFf60p2f = true, wakeHeal = true)
        assertTrue(ntscOn.validate().isEmpty())
        val ntscSteps = ntscOn.buildSteps()
        assertEquals(62, ntscSteps.size)
        assertTrue(ntscSteps.any { it.design == "rec_mag_c2_v1" })
        assertTrue(ntscSteps.any { it.design == "proxy_autogate_c2_v1" })
        assertTrue(ntscSteps.any { it.design == "cp_wake_heal_c2_v1" })
        assertTrue(ntscSteps.any { it.design == "ff60p_2f_8lane_c2_v1" })
        assertTrue(ntscSteps.any { it.design == "film_fx_live_c2_v1" })
        assertTrue(ntscSteps.any { it.design == "motion_lab_c2_v1" })
        assertTrue(ntscSteps.any { it.design == "raw_stack_c2_v1" })
        assertTrue(ntscSteps.any { it.design == "ghost_overlay_c2_v1" })
        assertTrue(ntscOn.toCliArgs().contains("--lab-ff60p-2f"))
        assertFalse(ntscOn.toCliArgs().contains("--no-wake-heal"))

        val ntscOff = ntscOn.copy(wakeHeal = false)
        assertTrue(ntscOff.validate().isEmpty())
        assertEquals(61, ntscOff.buildSteps().size)
        assertTrue(ntscOff.toCliArgs().contains("--no-wake-heal"))

        val ntscMasterBt = ntscOn.copy(imolaMaster = true, btMic = true)
        assertTrue(ntscMasterBt.validate().isEmpty())
        val masterBtSteps = ntscMasterBt.buildSteps()
        assertEquals(65, masterBtSteps.size)
        assertTrue(masterBtSteps.any { it.design == "imola_cinema_master_c2_v1" })
        assertTrue(masterBtSteps.any { it.design == "avcam_bt_audio_c2_v1" })
        assertTrue(masterBtSteps.any { it.design == "bt_mic_c2_v1" })
        assertTrue(ntscMasterBt.toCliArgs().contains("--imola-master"))
        assertTrue(ntscMasterBt.toCliArgs().contains("--bt-mic"))

        val ntscAf = ntscOn.copy(wakeHeal = false, afSpot = true)
        assertTrue(ntscAf.validate().isEmpty())
        assertEquals(64, ntscAf.buildSteps().size)
        assertTrue(ntscAf.toCliArgs().contains("--af-spot"))
        assertTrue(ntscAf.toCliArgs().contains("--no-wake-heal"))

        // Flagship PAL (--mode multi --pal): 53 steps Wake-Heal ON, 54 --imola-master, 52 OFF
        val palOn = SuitePlan(mode = SuiteMode.OG_MULTI, family = TvFamily.PAL, wakeHeal = true)
        assertTrue(palOn.validate().isEmpty())
        assertEquals(62, palOn.buildSteps().size)
        assertTrue(palOn.buildSteps().any { it.design == "cp_wake_heal_pal_c2_v1" })
        assertEquals(63, palOn.copy(imolaMaster = true).buildSteps().size)
        assertEquals(61, palOn.copy(wakeHeal = false).buildSteps().size)
    }

    @Test
    fun wave30SiliconLabMenusOnlyAndSingleResStepCountsAndWarnings() {
        // Wave 30 Unified All-FPS Open Gate + Lab Wake-Heal (47 steps ON, 46 w/ --no-wake-heal)
        val allfps = SuitePlan(mode = SuiteMode.MENUS_ONLY, labAllfps = true)
        assertTrue(allfps.validate().isEmpty())
        assertEquals(56, allfps.buildSteps().size)
        assertTrue(allfps.buildSteps().any { it.design == "dmmwb4688_c2_v1" })
        assertTrue(allfps.buildSteps().any { it.design == "og_allfps_cp_c2_v1" })
        assertTrue(allfps.buildSteps().any { it.design == "cp_wake_heal_lab_c2_v1" })
        assertTrue(allfps.toCliArgs().contains("--lab-allfps"))
        assertTrue(allfps.warnings().any { it.contains("Smart Proxy Auto-Gate active") })
        assertTrue(allfps.copy(disabledModules = setOf(ModuleToggle.PROXY_AUTOGATE)).warnings().any { it.contains("Proxy Recording = Off") })
        assertEquals(55, allfps.copy(wakeHeal = false).buildSteps().size)

        val s6k = SuitePlan(mode = SuiteMode.MENUS_ONLY, lab6k30pScope = true)
        assertTrue(s6k.validate().isEmpty())
        assertEquals(57, s6k.buildSteps().size)
        assertTrue(s6k.buildSteps().any { it.design == "play57proxy_c2_v2" })

        // Wave 27/28/30 Silicon Lab modes with default-ON Lab Wake-Heal (46 steps)
        val og30 = SuitePlan(mode = SuiteMode.MENUS_ONLY, labOg30p4k = true)
        assertTrue(og30.validate().isEmpty())
        assertEquals(55, og30.buildSteps().size)
        assertTrue(og30.buildSteps().any { it.design == "og30p_4k_cp_c2_v1" })
        assertTrue(og30.buildSteps().any { it.design == "cp_wake_heal_lab_c2_v1" })
        assertTrue(og30.toCliArgs().contains("--lab-og30p-4k"))

        val sc30 = SuitePlan(mode = SuiteMode.MENUS_ONLY, labScope30p12b = true)
        assertTrue(sc30.validate().isEmpty())
        assertEquals(55, sc30.buildSteps().size)
        assertTrue(sc30.buildSteps().any { it.design == "scope30p_12b_cp_c2_v1" })
        assertTrue(sc30.toCliArgs().contains("--lab-scope30p-12b"))
        assertTrue(sc30.warnings().any { it.contains("Smart Proxy Auto-Gate active") })

        val labPlans = listOf(
            Triple(SuitePlan(mode = SuiteMode.MENUS_ONLY, labSq240p = true), "--lab-sq240p", 55),
            Triple(SuitePlan(mode = SuiteMode.MENUS_ONLY, lab58k50p = true), "--lab-58k-50p", 57),
            Triple(SuitePlan(mode = SuiteMode.MENUS_ONLY, labOg1080120p = true), "--lab-og1080-120p", 55),
            Triple(SuitePlan(mode = SuiteMode.MENUS_ONLY, labOg1080Hfr = true), "--lab-og1080-hfr", 55),
            Triple(SuitePlan(mode = SuiteMode.MENUS_ONLY, family = TvFamily.PAL, labGate3Pal50 = true), "--lab-gate3-pal50", 55),
            Triple(SuitePlan(mode = SuiteMode.MENUS_ONLY, labScope120p = true), "--lab-scope120p", 55),
            Triple(SuitePlan(mode = SuiteMode.MENUS_ONLY, highfpsScope = true), "--highfps-scope", 54),
        )
        for ((p, flag, exp) in labPlans) {
            assertTrue("$p", p.validate().isEmpty())
            assertEquals("$p", exp, p.buildSteps().size)
            assertTrue(p.toCliArgs().contains(flag))
            assertTrue(p.warnings().any { it.contains("Smart Proxy Auto-Gate active") })
        }

        // Base menus-only: 49 steps in v43.0 (50 with --imola-master / --tune-grain, 51 with --bt-mic)
        val baseMenus = SuitePlan(mode = SuiteMode.MENUS_ONLY)
        assertTrue(baseMenus.validate().isEmpty())
        assertEquals(50, baseMenus.buildSteps().size)
        assertEquals(51, baseMenus.copy(imolaMaster = true).buildSteps().size)
        assertEquals(51, baseMenus.copy(tuneGrain = true).buildSteps().size)
        assertEquals(52, baseMenus.copy(btMic = true).buildSteps().size)
        val a2dpPlan = baseMenus.copy(btA2dp = true)
        assertTrue(a2dpPlan.validate().isEmpty())
        assertEquals(52, a2dpPlan.buildSteps().size)
        assertEquals(1, a2dpPlan.buildSteps().count { it.design == "avcam_bt_audio_c2_v1" })
        assertTrue(a2dpPlan.buildSteps().any { it.design == "bt_a2dp_mon_c2_v1" })
        assertTrue(a2dpPlan.toCliArgs().contains("--bt-a2dp"))

        // Wave 39 --usb-mic & Wave 43 --tc-jamsync standalone queue shared avcam_bt_audio_c2_v1 once (49 + 2 = 51)
        val usbMicPlan = baseMenus.copy(usbMic = true)
        assertTrue(usbMicPlan.validate().isEmpty())
        assertEquals(52, usbMicPlan.buildSteps().size)
        assertEquals(1, usbMicPlan.buildSteps().count { it.design == "avcam_bt_audio_c2_v1" })
        assertTrue(usbMicPlan.buildSteps().any { it.design == "usb_audio_mic_c2_v1" })

        val tcPlan = baseMenus.copy(tcJamsync = true)
        assertTrue(tcPlan.validate().isEmpty())
        assertEquals(52, tcPlan.buildSteps().size)
        assertEquals(1, tcPlan.buildSteps().count { it.design == "avcam_bt_audio_c2_v1" })
        assertTrue(tcPlan.buildSteps().any { it.design == "tc_jamsync_c2_v1" })
        assertEquals(51, baseMenus.copy(freedVp = true).buildSteps().size)
        assertEquals(51, baseMenus.copy(midiFiz = true).buildSteps().size)
        val instaxPlan = baseMenus.copy(instaxPrint = true)
        assertTrue(instaxPlan.validate().isEmpty())
        assertEquals(51, instaxPlan.buildSteps().size)
        assertTrue(instaxPlan.buildSteps().any { it.design == "instax_print_c2_v1" })
        assertTrue(instaxPlan.toCliArgs().contains("--instax-print"))

        // Wave 36-44 frontier opt-ins + shared avcam_bt_audio_c2_v1 deduplication
        val frontierPlan = baseMenus.copy(
            btA2dp = true,
            btEarbudMic = true,
            fieldTriggers = true,
            vintageLens = true,
            wifiGallery = true,
            appleLivePhoto = true,
            faceAfBurst = true,
            melaninLab = true,
            afPro = true,
            usbMic = true,
            qrLabs = true,
            srtMonitor = true,
            anamorphicIbis = true,
            tcJamsync = true,
            freedVp = true,
            midiFiz = true,
            instaxPrint = true,
        )
        assertTrue(frontierPlan.validate().isEmpty())
        assertEquals(68, frontierPlan.buildSteps().size)
        assertEquals(1, frontierPlan.buildSteps().count { it.design == "avcam_bt_audio_c2_v1" })
        for (fl in listOf("--bt-a2dp", "--bt-earbud-mic", "--field-triggers", "--vintage-lens", "--wifi-gallery", "--apple-live-photo", "--face-af-burst", "--melanin-lab", "--af-pro", "--usb-mic", "--qr-labs", "--srt-monitor", "--anamorphic-ibis", "--tc-jamsync", "--freed-vp", "--midi-fiz", "--instax-print")) {
            assertTrue(fl, frontierPlan.toCliArgs().contains(fl))
        }

        // Single-res Open Gate: 49 steps
        for (singleMode in listOf(
            SuiteMode.OG_4K,
            SuiteMode.OG_57K,
            SuiteMode.OG_69K,
            SuiteMode.OG_61K,
            SuiteMode.OG_65K,
            SuiteMode.OG_57K_4X3,
        )) {
            val sp = SuitePlan(mode = singleMode)
            assertTrue("$singleMode", sp.validate().isEmpty())
            assertEquals("$singleMode", 58, sp.buildSteps().size)
        }

        // Shutter-only: 1 step
        assertEquals(1, SuitePlan(mode = SuiteMode.SHUTTER_ONLY).buildSteps().size)
    }

    @Test
    fun wave30ConflictGuardsAndFx3WarningMatchCli() {
        // --af-spot with Wake-Heal ON rejected on NTSC Flagship, PAL Flagship & Lab Wake-Heal
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, labFf60p2f = true, wakeHeal = true, afSpot = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, family = TvFamily.PAL, wakeHeal = true, afSpot = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, labAllfps = true, wakeHeal = true, afSpot = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, labAllfps = true, wakeHeal = false, afSpot = true).validate().isEmpty())
        // --imola-master / --tune-grain / --bt-mic / --af-spot guards
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, imolaMaster = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, tuneGrain = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, btMic = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, btA2dp = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, btEarbudMic = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, fieldTriggers = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, vintageLens = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, wifiGallery = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, appleLivePhoto = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, faceAfBurst = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, tcJamsync = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, freedVp = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, midiFiz = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, instaxPrint = true).validate().isNotEmpty())
        // Wave 54 (0x00C2FD00..0x00C2FD3F): anamorphicIbis coexists with highfpsScope & afSpot; conflicts with labAllfps/lab58k50p/labOg1080Hfr
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, anamorphicIbis = true, highfpsScope = true).validate().isEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, labFf60p2f = true, wakeHeal = false, anamorphicIbis = true, afSpot = true).validate().isEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, anamorphicIbis = true, labAllfps = true, wakeHeal = false).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, family = TvFamily.PAL, anamorphicIbis = true, lab58k50p = true, wakeHeal = false).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, anamorphicIbis = true, labOg1080Hfr = true, wakeHeal = false).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, lab58k50p = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, lab58k50p = true, labSq240p = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, afSpot = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, imolaMaster = true, tuneGrain = true).validate().isNotEmpty())
        // Silicon Lab mode constraints
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, labAllfps = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, labAllfps = true, labOg1080120p = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, family = TvFamily.NTSC, labGate3Pal50 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, family = TvFamily.PAL, labGate3Pal50 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, family = TvFamily.PAL, labOg30p4k = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, labOg30p4k = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, family = TvFamily.PAL, labScope30p12b = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, labOg30p4k = true, labScope30p12b = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, labOg1080Hfr = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, labScope120p = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.MENUS_ONLY, labOg1080Hfr = true, labScope120p = true).validate().isNotEmpty())
        // Legacy conflict guards
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, proBitrate = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, hevc25 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_4K, family = TvFamily.PAL, hevc30 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, precap = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, disabledModules = setOf(ModuleToggle.BIG6)).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, disabledModules = setOf(ModuleToggle.FX3)).validate().isNotEmpty())

        // Disabling motion_lab / raw_stack / ghost_overlay / rec_mag emits --no-* and drops 1 step
        val noMotionLab = SuitePlan(mode = SuiteMode.OG_MULTI, labFf60p2f = true, disabledModules = setOf(ModuleToggle.MOTION_LAB))
        assertEquals(60, noMotionLab.buildSteps().size)
        assertTrue(noMotionLab.toCliArgs().contains("--no-motion-lab"))
        val noRawStack = SuitePlan(mode = SuiteMode.OG_MULTI, labFf60p2f = true, disabledModules = setOf(ModuleToggle.RAW_STACK))
        assertEquals(60, noRawStack.buildSteps().size)
        assertTrue(noRawStack.toCliArgs().contains("--no-raw-stack"))
        val noGhost = SuitePlan(mode = SuiteMode.OG_MULTI, labFf60p2f = true, disabledModules = setOf(ModuleToggle.GHOST_OVERLAY))
        assertEquals(60, noGhost.buildSteps().size)
        assertTrue(noGhost.toCliArgs().contains("--no-ghost-overlay"))
        val noRecMag = SuitePlan(mode = SuiteMode.OG_MULTI, labFf60p2f = true, disabledModules = setOf(ModuleToggle.REC_MAG))
        assertEquals(60, noRecMag.buildSteps().size)
        assertTrue(noRecMag.toCliArgs().contains("--no-rec-mag"))

        // Non-fatal FX3 warning
        val fx3Off = SuitePlan(mode = SuiteMode.OG_MULTI, disabledModules = setOf(ModuleToggle.FX3, ModuleToggle.MAIN_CTRL))
        assertTrue(fx3Off.validate().isEmpty())
        assertTrue(fx3Off.warnings().any { it.contains("FL2/FL3") })
    }

    @Test
    fun pinManifestParseRejectsMalformedHashRowsAndWrongTarget() {
        val goodSha = "a".repeat(64)
        val goodShaUpper = "B".repeat(64)
        val badNonHex = "g".repeat(64)

        val wrapped = PinManifest.parse(
            "{\"model\":\"ILCE-7CM2\",\"firmware\":\"2.01\",\"pins\":{\"13:dmmwb4688_c2_v1\":\"$goodShaUpper\"}}"
        )
        assertEquals("b".repeat(64), wrapped.pins["13:dmmwb4688_c2_v1"])

        val flat = PinManifest.parse("{\"19:shutter_dial_c2_v22\":\"$goodSha\"}")
        assertEquals(goodSha, flat.pins["19:shutter_dial_c2_v22"])

        // Malformed rows alongside a valid hash MUST throw IllegalArgumentException (never silently skip!)
        val badManifests = listOf(
            "{\"pins\":{\"13:ok\":\"$goodSha\",\"16:bad_short\":\"deadbeef\"}}",
            "{\"pins\":{\"13:ok\":\"$goodSha\",\"16:bad_nonhex\":\"$badNonHex\"}}",
            "{\"pins\":{\"13:ok\":\"$goodSha\",\"16:bad_empty\":\"\"}}",
            "{\"pins\":{\"13:ok\":\"$goodSha\",\"16:bad_num\":12345}}",
            "{\"pins\":{\"13:ok\":\"$goodSha\",\"16:bad_null\":null}}",
            "{\"pins\":{\"13:ok\":\"$goodSha\",\"16:bad_obj\":{}}}",
            "{\"model\":\"ILCE-7M4\",\"firmware\":\"2.01\",\"pins\":{\"13:ok\":\"$goodSha\"}}",
            "{\"model\":\"ILCE-7CM2\",\"firmware\":\"5.00\",\"pins\":{\"13:ok\":\"$goodSha\"}}",
            "{\"pins\":{\"13:ok\":\"$goodSha\",\"13:ok\":\"$goodSha\"}}",
            "{\"pins\":{}}",
            "{\"pins\":[]}",
            "{\"13:ok\":\"$goodSha\"} trailing",
        )
        for (raw in badManifests) {
            try {
                PinManifest.parse(raw)
                fail("Expected PinManifest.parse to reject malformed manifest: $raw")
            } catch (_: IllegalArgumentException) {
                // expected
            }
        }
    }

    @Test
    fun readServiceAnswerSizeDecodesUnsignedAndRejectsOverflow() {
        assertEquals(0, SenserServiceClient.decodeServiceAnswerSize(0))
        assertEquals(4, SenserServiceClient.decodeServiceAnswerSize(4))
        assertEquals(43_512, SenserServiceClient.decodeServiceAnswerSize(43_512))
        assertEquals(
            SonyUsbConstants.MAX_SERVICE_READ_BYTES,
            SenserServiceClient.decodeServiceAnswerSize(SonyUsbConstants.MAX_SERVICE_READ_BYTES),
        )

        val invalidSizes = listOf(
            -1, // 0xFFFFFFFF unsigned
            Int.MIN_VALUE, // 0x80000000 unsigned
            0x80000004u.toInt(),
            SonyUsbConstants.MAX_SERVICE_READ_BYTES + 1,
        )
        for (bad in invalidSizes) {
            try {
                SenserServiceClient.decodeServiceAnswerSize(bad)
                fail("Expected decodeServiceAnswerSize to reject $bad (unsigned=${bad.toUInt()})")
            } catch (_: IOException) {
                // expected
            }
        }
    }

    @Test
    fun cleanupStagedLibraryFailsClosedWhenDeleteFailsOrLibRemainsPresent() {
        // 1. Delete succeeds and post-delete confirms ST_NO_FILE (present == false) -> passes
        SenserServiceClient.cleanupStagedLibraryOrThrow(
            deleteFn = {},
            checkPresentFn = { false },
            stepLabel = "step 1 (ok)",
        )

        // 2. FILE_DELETE2 throws (e.g. ST_REMOVE_FAILED) -> MUST throw IOException, never swallow
        try {
            SenserServiceClient.cleanupStagedLibraryOrThrow(
                deleteFn = { throw IOException("FILE_DELETE2 failed: 0x1000000b") },
                checkPresentFn = { false },
                stepLabel = "step 1 (del_fail)",
            )
            fail("Expected IOException when FILE_DELETE2 fails")
        } catch (e: IOException) {
            assertTrue(e.message!!.contains("CRITICAL"))
        }

        // 3. FILE_DELETE2 succeeds but libJit.so still reported present -> MUST throw IOException
        try {
            SenserServiceClient.cleanupStagedLibraryOrThrow(
                deleteFn = {},
                checkPresentFn = { true },
                stepLabel = "step 1 (stranded)",
            )
            fail("Expected IOException when libJit.so remains present after delete")
        } catch (e: IOException) {
            assertTrue(e.message!!.contains("CRITICAL"))
            assertTrue(e.message!!.contains("ST_NO_FILE"))
        }

        // 4. Post-delete getFile throws -> MUST throw IOException and preserve primaryError as suppressed
        val primary = IOException("SET_FILE2 timeout")
        try {
            SenserServiceClient.cleanupStagedLibraryOrThrow(
                deleteFn = {},
                checkPresentFn = { throw IOException("USB read timeout") },
                stepLabel = "step 1 (verify_err)",
                primaryError = primary,
            )
            fail("Expected IOException when post-delete ST_NO_FILE verification throws")
        } catch (e: IOException) {
            assertTrue(e.message!!.contains("CRITICAL"))
            assertTrue(e.suppressed.contains(primary))
        }
    }
}
