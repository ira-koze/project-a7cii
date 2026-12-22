package org.a7ciiresearch.loader

import org.a7ciiresearch.loader.model.ModuleToggle
import org.a7ciiresearch.loader.model.SuiteMode
import org.a7ciiresearch.loader.model.SuitePlan
import org.a7ciiresearch.loader.model.TvFamily
import org.a7ciiresearch.loader.usb.SenserServiceClient
import org.a7ciiresearch.loader.usb.SonyUsbConstants
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Pure-JVM unit tests for Wave 5 Android loader defect fixes (RT-01, RT-05, RT-06, RT-08, RT-10).
 */
class SonyUsbAndSuitePlanTest {

    @Test
    fun evaluateReadcheckIgnoresLevel1PcieErrorsBeforeActiveLevel() {
        // Real ILCE-7CM2 Ver. 2.01 Level 1 /proc/driver/pcie/* preamble emits 10 "!! read failed -21" lines
        val pcieNoise = (0..9).joinToString("") { i ->
            "== file /proc/driver/pcie/$i\n\n!! read failed -21\n\n== end 0 bytes\n"
        }
        val body =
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
                "buffer released\n" +
                "== done, bytes written before this line: 94586\n"

        val verdict = SenserServiceClient.evaluateReadcheckResult(body, expectedLevel = 13)
        assertTrue("Expected DONE verdict despite Level 1 pcie !! lines, got: $verdict", verdict.ok)
        assertFalse(verdict.undoIncomplete)
        assertEquals("DONE", verdict.reason)
    }

    @Test
    fun evaluateReadcheckRejectsProblemInsideActiveLevelSection() {
        val body =
            "readcheck 1 level 16\n" +
                "== level 16: apply the words of og_multi_cp_c2_v1\n" +
                "!! guard mismatch at 0x004d43b0; nothing is written\n" +
                "== done, bytes written before this line: 1200\n"

        val verdict = SenserServiceClient.evaluateReadcheckResult(body, expectedLevel = 16)
        assertFalse(verdict.ok)
        assertFalse(verdict.undoIncomplete)
    }

    @Test
    fun evaluateReadcheckAcceptsNothingToDoAndDetectsTruncatedUndoIncomplete() {
        val idempotent =
            "readcheck 1 level 19\n" +
                "!! read failed -21\n" +
                "== level 19: apply the main-processor sites of shutter_dial_c2_v21\n" +
                "NOTHING TO DO: every site already holds the target bytes\n" +
                "== done, bytes written before this line: 4200\n"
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
    }

    @Test
    fun usbTimeoutsProvideSafeHeadroomForSlowModules() {
        assertTrue(SonyUsbConstants.DEFAULT_TIMEOUT_MS >= 15_000)
        assertTrue(SonyUsbConstants.SET_FILE2_TIMEOUT_MS >= 30_000)
    }

    @Test
    fun menusOnlyIncludesUniversalDsqAndWave10Modules() {
        val menusDefault = SuitePlan(mode = SuiteMode.MENUS_ONLY)
        val defaultSteps = menusDefault.buildSteps()
        assertEquals(20, defaultSteps.size)
        assertFalse(defaultSteps.any { it.design == "dsqmenu_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "evffill_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "focusmap_og_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "markers_og_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "dsqmenu_c2_v2" })
        assertTrue(defaultSteps.any { it.design == "film_rolls_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "xpan_cp_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "xpan_stills_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "stills_fx_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "shutter_dial_c2_v22" })
        assertTrue(defaultSteps.any { it.design == "fx3_pack_c2_v3" })
        assertTrue(defaultSteps.any { it.design == "main_control_c2_v2" })
        assertTrue(defaultSteps.any { it.design == "battery_ui_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "big6_pro_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "cinema_pro_pack_c2_v1" })
        assertTrue(defaultSteps.any { it.design == "frontier_cinema_c2_v1" })
        // menus-only: evffill + focusmap_og + markers_og + dsqmenu_c2_v2 first; scope_osd then the Wave 10 stills trio last
        assertEquals(listOf("evffill_c2_v1", "focusmap_og_c2_v1", "markers_og_c2_v1", "dsqmenu_c2_v2", "shutter_dial_c2_v22"), defaultSteps.take(5).map { it.design })
        assertEquals(
            listOf("scope_osd_c2_v1", "film_rolls_c2_v1", "xpan_cp_c2_v1", "xpan_stills_c2_v1", "stills_fx_c2_v1"),
            defaultSteps.takeLast(5).map { it.design },
        )

        val menusPalHevcPro = SuitePlan(
            mode = SuiteMode.MENUS_ONLY,
            family = TvFamily.PAL,
            hevc25 = true,
            proBitrate = true,
        )
        assertTrue(menusPalHevcPro.validate().isEmpty())
        val hevcSteps = menusPalHevcPro.buildSteps()
        assertEquals(22, hevcSteps.size)
        val frontierIdx = hevcSteps.indexOfFirst { it.design == "frontier_cinema_c2_v1" }
        assertEquals("hevc25_c2_v1", hevcSteps[frontierIdx + 1].design)
        assertEquals("bitrate_4k_pro_c2_v1", hevcSteps[frontierIdx + 2].design)
        assertEquals("scope_osd_c2_v1", hevcSteps[frontierIdx + 3].design)
        assertEquals("stills_fx_c2_v1", hevcSteps.last().design)

        assertEquals(
            21,
            SuitePlan(mode = SuiteMode.MENUS_ONLY, precap = true, disabledModules = setOf(ModuleToggle.SLEEPERS)).buildSteps().size,
        )
        assertEquals(22, SuitePlan(mode = SuiteMode.MENUS_ONLY, hevc30 = true, proBitrate = true).buildSteps().size)
        assertEquals(1, SuitePlan(mode = SuiteMode.SHUTTER_ONLY).buildSteps().size)
    }

    @Test
    fun wave10StepCountsMatchSelftestSummary() {
        val expected = listOf(
            SuitePlan(mode = SuiteMode.OG_MULTI) to 29,
            SuitePlan(mode = SuiteMode.OG_MULTI, family = TvFamily.PAL) to 29,
            SuitePlan(mode = SuiteMode.OG_MULTI, hevc30 = true) to 30,
            SuitePlan(mode = SuiteMode.OG_MULTI, family = TvFamily.PAL, hevc25 = true) to 30,
            SuitePlan(mode = SuiteMode.OG_4K) to 28,
            SuitePlan(mode = SuiteMode.OG_4K, proBitrate = true) to 29,
            SuitePlan(mode = SuiteMode.OG_4K, hevc30 = true, proBitrate = true) to 30,
            SuitePlan(mode = SuiteMode.OG_4K, family = TvFamily.PAL, hevc25 = true, proBitrate = true) to 30,
            SuitePlan(mode = SuiteMode.OG_57K) to 28,
            SuitePlan(mode = SuiteMode.OG_57K, siHevc = true) to 29,
            SuitePlan(mode = SuiteMode.OG_57K, family = TvFamily.PAL) to 28,
            SuitePlan(mode = SuiteMode.OG_69K) to 28,
            SuitePlan(mode = SuiteMode.OG_61K, hevc25 = true) to 29,
            SuitePlan(mode = SuiteMode.OG_65K) to 28,
            SuitePlan(mode = SuiteMode.OG_57K_4X3) to 28,
            SuitePlan(mode = SuiteMode.MENUS_ONLY) to 20,
            SuitePlan(mode = SuiteMode.MENUS_ONLY, proBitrate = true) to 21,
            SuitePlan(mode = SuiteMode.SHUTTER_ONLY) to 1,
        )
        for ((plan, count) in expected) {
            assertTrue("$plan", plan.validate().isEmpty())
            assertEquals("$plan", count, plan.buildSteps().size)
        }
        for (mode in SuiteMode.entries.filter { it != SuiteMode.SHUTTER_ONLY }) {
            val base = SuitePlan(mode = mode).buildSteps().size
            for (mod in listOf(ModuleToggle.FILM_ROLLS, ModuleToggle.STILLS_FX, ModuleToggle.XPAN, ModuleToggle.DSQ, ModuleToggle.FOCUSMAP_OG, ModuleToggle.MARKERS_OG)) {
                assertFalse(mod.openGateOnly)
                val size = SuitePlan(mode = mode, disabledModules = setOf(mod)).buildSteps().size
                assertEquals("$mode $mod", base - mod.stepWeight, size)
            }
        }
        assertEquals(2, ModuleToggle.XPAN.stepWeight)
        assertEquals(2, ModuleToggle.DSQ.stepWeight)
        assertEquals(1, ModuleToggle.FOCUSMAP_OG.stepWeight)
        assertEquals(1, ModuleToggle.MARKERS_OG.stepWeight)
        assertEquals("Universal EVF/LCD/HDMI Anamorphic De-Squeeze (Off, 1.33x..2.0x, V)", ModuleToggle.DSQ.label)
    }

    @Test
    fun fx3OffWithoutFilmRollsWarnsButStaysValid() {
        val plan = SuitePlan(mode = SuiteMode.OG_MULTI, disabledModules = setOf(ModuleToggle.FX3, ModuleToggle.MAIN_CTRL))
        assertTrue(plan.validate().isEmpty())
        assertEquals(1, plan.warnings().size)
        assertTrue(plan.warnings()[0].contains("FL2/FL3"))
        assertTrue(
            SuitePlan(
                mode = SuiteMode.MENUS_ONLY,
                disabledModules = setOf(ModuleToggle.FX3, ModuleToggle.MAIN_CTRL, ModuleToggle.FILM_ROLLS),
            ).warnings().isEmpty()
        )
        assertTrue(SuitePlan().warnings().isEmpty())
    }

    @Test
    fun multiModeStepCountsAndWave6ConflictValidationMatchCli() {
        val multiNtsc = SuitePlan(mode = SuiteMode.OG_MULTI)
        assertTrue(multiNtsc.validate().isEmpty())
        val multiSteps = multiNtsc.buildSteps()
        assertEquals(29, multiSteps.size)
        assertEquals("lcdfill_c2_v2", multiSteps[4].design)
        assertEquals("evffill_c2_v1", multiSteps[5].design) // step 6 in multi
        assertEquals("focusmap_og_c2_v1", multiSteps[6].design) // step 7 in multi
        assertEquals("markers_og_c2_v1", multiSteps[7].design) // step 8 in multi
        val dsqMenuIdx = multiSteps.indexOfFirst { it.design == "dsqmenu_c2_v2" }
        assertEquals("play57proxy_c2_v2", multiSteps[dsqMenuIdx - 1].design)
        assertEquals("og_menu_c2_v1", multiSteps[dsqMenuIdx + 1].design)
        assertEquals(
            listOf("scope_osd_c2_v1", "film_rolls_c2_v1", "xpan_cp_c2_v1", "xpan_stills_c2_v1", "stills_fx_c2_v1"),
            multiSteps.takeLast(5).map { it.design },
        )

        val multiPalHevc = SuitePlan(mode = SuiteMode.OG_MULTI, family = TvFamily.PAL, hevc25 = true)
        assertTrue(multiPalHevc.validate().isEmpty())
        val palSteps = multiPalHevc.buildSteps()
        assertEquals(30, palSteps.size)
        val hevcIdx = palSteps.indexOfFirst { it.design == "hevc25_c2_v1" }
        val dsqIdx = palSteps.indexOfFirst { it.design == "dsqmenu_c2_v2" }
        assertTrue("In Open Gate modes hevc25 precedes dsqmenu", hevcIdx in 0 until dsqIdx)

        val mode4kProHevc30 = SuitePlan(mode = SuiteMode.OG_4K, hevc30 = true, proBitrate = true)
        assertTrue(mode4kProHevc30.validate().isEmpty())
        val steps4k = mode4kProHevc30.buildSteps()
        assertEquals(30, steps4k.size)
        assertTrue(steps4k.any { it.design == "bitrate_4k_pro_c2_v1" })
        assertTrue(steps4k.any { it.design == "hevc25_c2_v1" })

        // Wave 5 & Wave 6 conflict guards
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, hevc25 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_65K, hevc25 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_4K, family = TvFamily.PAL, hevc30 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_61K, hevc30 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_4K, hevc25 = true, hevc30 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_57K, siHevc = true, hevc30 = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, proBitrate = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_57K, proBitrate = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_69K, proBitrate = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_61K, proBitrate = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_65K, proBitrate = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_57K_4X3, proBitrate = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, proBitrate = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_57K, si = true, siHevc = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_4K, si = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, legacy4k = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.SHUTTER_ONLY, precap = true).validate().isNotEmpty())
        assertTrue(SuitePlan(mode = SuiteMode.OG_MULTI, precap = true).validate().isNotEmpty())
        assertTrue(
            SuitePlan(
                mode = SuiteMode.MENUS_ONLY,
                precap = true,
                disabledModules = setOf(ModuleToggle.SLEEPERS),
            ).validate().isEmpty()
        )
        assertTrue(
            SuitePlan(mode = SuiteMode.OG_MULTI, disabledModules = setOf(ModuleToggle.BIG6)).validate().isNotEmpty()
        )
        assertTrue(
            SuitePlan(mode = SuiteMode.OG_MULTI, disabledModules = setOf(ModuleToggle.FX3)).validate().isNotEmpty()
        )
        assertTrue(
            SuitePlan(
                mode = SuiteMode.OG_MULTI,
                disabledModules = setOf(ModuleToggle.BIG6, ModuleToggle.BIG6_PRO),
            ).validate().isEmpty()
        )
        assertTrue(
            SuitePlan(
                mode = SuiteMode.OG_MULTI,
                disabledModules = setOf(ModuleToggle.FX3, ModuleToggle.MAIN_CTRL),
            ).validate().isEmpty()
        )
    }
}
