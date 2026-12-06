package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri

/** Games with a working port, keyed by catalogue id. */
object Ports {
    data class Port(
        /** What the user needs to add, in plain words. */
        val filesHint: String,
        /** Checks the user's file: (ok, message). Runs off the main thread. */
        val check: (Context, Uri) -> Pair<Boolean, String>,
        val newCore: () -> GameCore,
        /** True when the game can come as a folder of files (DOS games) as well as one file. */
        val folders: Boolean = false,
        /** For folder games: packs the folder into one file for a game APK. */
        val packFolder: ((Context, Uri, java.io.File) -> java.io.File)? = null,
    )

    private fun checkRomSet(set: RomSet): (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val r = set.load(ctx, uri)
        if (r.complete) true to "ROM set checked: all ${r.matched} files match."
        else false to "Missing ${r.missing.size} of ${set.files.size} files: " +
            r.missing.take(5).joinToString(", ") { it.name } + if (r.missing.size > 5) ", …" else ""
    }

    private fun checkRomSets(sets: List<RomSet>): (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val results = sets.map { it to it.load(ctx, uri) }
        val done = results.firstOrNull { it.second.complete }
        if (done != null) true to "ROM set \"${done.first.setName}\" checked: all ${done.second.matched} files match."
        else {
            val (set, r) = results.maxByOrNull { it.second.matched }!!
            false to "Closest is \"${set.setName}\", missing ${r.missing.size} of ${set.files.size} files: " +
                r.missing.take(5).joinToString(", ") { it.name } + if (r.missing.size > 5) ", …" else ""
        }
    }

    private val checkNes: (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val image = ctx.contentResolver.openInputStream(uri)?.use { it.readBytes() }
        if (image == null) false to "Could not open the file."
        else NesNative.inspect(image).let { it.ok to it.message }
    }

    private val checkSms: (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val image = ctx.contentResolver.openInputStream(uri)?.use { it.readBytes() }
        if (image == null) false to "Could not open the file."
        else SmsNative.inspect(image).let { it.ok to it.message }
    }

    private val checkPce: (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val image = ctx.contentResolver.openInputStream(uri)?.use { it.readBytes() }
        if (image == null) false to "Could not open the file."
        else PceNative.inspect(image).let { it.ok to it.message }
    }

    private val checkAmiga: (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val image = ctx.contentResolver.openInputStream(uri)?.use { it.readBytes() }
        if (image == null) false to "Could not open the file."
        else AmigaNative.inspect(image).let { it.ok to it.message }
    }

    private val checkC64: (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val image = ctx.contentResolver.openInputStream(uri)?.use { it.readBytes() }
        if (image == null) false to "Could not open the file."
        else C64Native.inspect(image).let { it.ok to it.message }
    }

    private val checkMd: (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val image = ctx.contentResolver.openInputStream(uri)?.use { it.readBytes() }
        if (image == null) false to "Could not open the file."
        else MdNative.inspect(image).let { it.ok to it.message }
    }

    private val checkGb: (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val image = ctx.contentResolver.openInputStream(uri)?.use { it.readBytes() }
        if (image == null) false to "Could not open the file."
        else GbNative.inspect(image).let { it.ok to it.message }
    }

    private val checkSnes: (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val image = ctx.contentResolver.openInputStream(uri)?.use { it.readBytes() }
        if (image == null) false to "Could not open the file."
        else SnesNative.inspect(image).let { it.ok to it.message }
    }

    private val checkA78: (Context, Uri) -> Pair<Boolean, String> = { ctx, uri ->
        val image = ctx.contentResolver.openInputStream(uri)?.use { it.readBytes() }
        if (image == null) false to "Could not open the file."
        else A78Native.inspect(image).let { it.ok to it.message }
    }

    private val ports = mapOf(
        "appoooh" to Port(
            filesHint = "your Appoooh arcade ROM set as a zip (MAME set name \"appoooh\")",
            check = checkRomSet(AppooohNative.romSet),
            newCore = { AppooohCore() },
        ),
        "wwf-superstars-1989" to Port(
            filesHint = "your WWF Superstars arcade ROM set as a zip (MAME set \"wwfsstar\" or the " +
                "bootleg \"wwfsstarb\")",
            check = checkRomSets(WwfSuperstarsNative.sets),
            newCore = { WwfSuperstarsCore() },
        ),
        "wwf-wrestlefest" to Port(
            filesHint = "your WWF WrestleFest arcade ROM set as a zip (MAME set \"wwfwfest\", or the US " +
                "\"wwfwfestu\" / \"wwfwfestu1\" or Japanese \"wwfwfestj\")",
            check = checkRomSets(WwfWrestleFestNative.sets),
            newCore = { WwfWrestleFestCore() },
        ),
        "m-u-s-c-l-e-tag-team-match" to Port(
            filesHint = "your M.U.S.C.L.E. cartridge as a .nes file (the US release or the Japanese " +
                "Kinnikuman: Muscle Tag Match both work)",
            check = checkNes,
            newCore = { NesCore("M.U.S.C.L.E.") },
        ),
        "nes-pro-wrestling" to Port(
            filesHint = "your Pro Wrestling NES cartridge as a .nes file",
            check = checkNes,
            newCore = { NesCore("Pro Wrestling") },
        ),
        "wwf-wrestlemania-1989" to Port(
            filesHint = "your WWF WrestleMania NES cartridge as a .nes file",
            check = checkNes,
            newCore = { NesCore("WWF WrestleMania") },
        ),
        "hal-wrestling" to Port(
            filesHint = "your HAL Wrestling Game Boy cartridge as a .gb file",
            check = checkGb,
            newCore = { GbCore("HAL Wrestling") },
        ),
        "wwf-wrestlemania-challenge" to Port(
            filesHint = "your WWF WrestleMania Challenge NES cartridge as a .nes file",
            check = checkNes,
            newCore = { NesCore("WWF WrestleMania Challenge") },
        ),
        "cutie-suzuki-no-ringside-angel" to Port(
            filesHint = "your Cutie Suzuki no Ringside Angel Mega Drive cartridge (.md, .bin, .gen or .smd)",
            check = checkMd,
            newCore = { MdCore("Cutie Suzuki no Ringside Angel") },
        ),
        "superstar-pro-wrestling" to Port(
            filesHint = "your Superstar Pro Wrestling NES/Famicom cartridge as a .nes file",
            check = checkNes,
            newCore = { NesCore("Superstar Pro Wrestling") },
        ),
        "wcw-wrestling" to Port(
            filesHint = "your WCW World Championship Wrestling NES cartridge as a .nes file",
            check = checkNes,
            newCore = { NesCore("WCW World Championship Wrestling") },
        ),
        "sega-pro-wrestling" to Port(
            filesHint = "your Pro Wrestling Master System cartridge as a .sms file",
            check = checkSms,
            newCore = { SmsCore("Pro Wrestling") },
        ),
        "fire-pro-wrestling-combination-tag" to Port(
            filesHint = "your Fire Pro Wrestling Combination Tag HuCard as a .pce file",
            check = checkPce,
            newCore = { PceCore("Fire Pro Wrestling Combination Tag") },
        ),
        "fire-pro-wrestling-2nd-bout" to Port(
            filesHint = "your Fire Pro Wrestling 2nd Bout HuCard as a .pce file",
            check = checkPce,
            newCore = { PceCore("Fire Pro Wrestling 2nd Bout") },
        ),
        "super-fire-pro-wrestling" to Port(
            filesHint = "your Super Fire Pro Wrestling Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Super Fire Pro Wrestling") },
        ),
        "wwf-superstars-1991" to Port(
            filesHint = "your WWF Superstars Game Boy cartridge as a .gb file",
            check = checkGb,
            newCore = { GbCore("WWF Superstars") },
        ),
        "shin-nippon-pro-wrestling-toukon-sanjushi" to Port(
            filesHint = "your Shin Nippon Pro Wrestling: Toukon Sanjushi Game Boy cartridge as a .gb file",
            check = checkGb,
            newCore = { GbCore("Shin Nippon Pro Wrestling: Toukon Sanjushi") },
        ),
        "wwf-super-wrestlemania" to Port(
            filesHint = "your WWF Super WrestleMania Super Nintendo cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("WWF Super WrestleMania") },
        ),
        "thunder-pro-wrestling-retsuden" to Port(
            filesHint = "your Thunder Pro Wrestling Retsuden Mega Drive cartridge (.md, .bin, .gen or .smd)",
            check = checkMd,
            newCore = { MdCore("Thunder Pro Wrestling Retsuden") },
        ),
        "wwf-superstars-2" to Port(
            filesHint = "your WWF Superstars 2 Game Boy cartridge as a .gb file",
            check = checkGb,
            newCore = { GbCore("WWF Superstars 2") },
        ),
        "kinnikuman-dirty-challenger" to Port(
            filesHint = "your Kinnikuman: Dirty Challenger Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Kinnikuman: Dirty Challenger") },
        ),
        "wwf-wrestlemania-steel-cage-challenge" to Port(
            filesHint = "your WWF WrestleMania: Steel Cage Challenge NES cartridge as a .nes file",
            check = checkNes,
            newCore = { NesCore("WWF WrestleMania: Steel Cage Challenge") },
        ),
        "fire-pro-wrestling-3-legend-bout" to Port(
            filesHint = "your Fire Pro Wrestling 3: Legend Bout HuCard as a .pce file",
            check = checkPce,
            newCore = { PceCore("Fire Pro Wrestling 3: Legend Bout") },
        ),
        "super-fire-pro-wrestling-2" to Port(
            filesHint = "your Super Fire Pro Wrestling 2 Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Super Fire Pro Wrestling 2") },
        ),
        "sgt-slaughter-s-mat-wars" to Port(
            filesHint = "your Sgt. Slaughter's Mat Wars C64 disk as a .d64 file",
            check = checkC64,
            newCore = { C64Core("Sgt. Slaughter's Mat Wars") },
        ),
        "alex-demeo-s-title-match-pro-wrestling" to Port(
            filesHint = "your Title Match Pro Wrestling 7800 cartridge as a .a78 file",
            check = checkA78,
            newCore = { A78Core("Title Match Pro Wrestling") },
        ),
        "microleague-wrestling" to Port(
            filesHint = "your MicroLeague Wrestling DOS game: its folder, or a zip of it (MLW2.EXE with the " +
                "DIBIASE and SAVAGE match folders)",
            check = { ctx, uri -> DosNative.check(ctx, uri, "MLW2.EXE") },
            newCore = { DosCore("MicroLeague Wrestling", "MLW2.EXE") },
            folders = true,
            packFolder = { ctx, uri, out -> DosNative.zipFolder(ctx, uri, "MLW2.EXE", out) },
        ),
        "wwf-wrestlemania-1991" to Port(
            filesHint = "your WWF WrestleMania DOS game: its folder, or a zip of it (WWF.EXE with WWF.1 and WWF.2)",
            check = { ctx, uri -> DosNative.check(ctx, uri, "WWF.EXE") },
            newCore = { DosCore("WWF WrestleMania", "WWF.EXE", wrestleMania91) },
            folders = true,
            packFolder = { ctx, uri, out -> DosNative.zipFolder(ctx, uri, "WWF.EXE", out) },
        ),
        "wwf-european-rampage-tour" to Port(
            filesHint = "your WWF European Rampage Tour DOS game: its folder, or a zip of it (started by WWF.COM, " +
                "with WWF.EXE)",
            check = { ctx, uri -> DosNative.check(ctx, uri, "WWF.COM") },
            newCore = { DosCore("WWF European Rampage Tour", "WWF.COM", europeanRampage) },
            folders = true,
            packFolder = { ctx, uri, out -> DosNative.zipFolder(ctx, uri, "WWF.COM", out) },
        ),
        "wwf-royal-rumble-1993" to Port(
            filesHint = "your WWF Royal Rumble Super NES cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("WWF Royal Rumble") },
        ),
        "zen-nippon-pro-wrestling" to Port(
            filesHint = "your Zen-Nippon Pro Wrestling Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Zen-Nippon Pro Wrestling") },
        ),
        "onita-atsushi-fmw" to Port(
            filesHint = "your Onita Atsushi FMW Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Onita Atsushi FMW") },
        ),
        "wwf-king-of-the-ring" to Port(
            filesHint = "your WWF King of the Ring Game Boy cartridge as a .gb file",
            check = checkGb,
            newCore = { GbCore("WWF King of the Ring") },
        ),
        "super-fire-pro-wrestling-iii-final-bout" to Port(
            filesHint = "your Super Fire Pro Wrestling III: Final Bout Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Super Fire Pro Wrestling III") },
        ),
        "zen-nippon-pro-wrestling-dash-sekai-saikyou-tag" to Port(
            filesHint = "your Zen-Nippon Pro Wrestling Dash Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Zen-Nippon Pro Wrestling Dash") },
        ),
        "wwf-rage-in-the-cage" to Port(
            filesHint = "your WWF Rage in the Cage Sega CD disc image: a zip of it, or its folder (the .cue with its .bin files)",
            check = { ctx, uri -> SegaCdNative.check(ctx, uri) },
            newCore = { SegaCdCore("WWF Rage in the Cage") },
            folders = true,
            packFolder = { ctx, uri, out -> SegaCdNative.zipFolder(ctx, uri, out) },
        ),
        "wcw-superbrawl-wrestling" to Port(
            filesHint = "your WCW SuperBrawl Wrestling Super NES cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("WCW SuperBrawl Wrestling") },
        ),
        "super-fire-pro-wrestling-special" to Port(
            filesHint = "your Super Fire Pro Wrestling Special Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Super Fire Pro Wrestling Special") },
        ),
        "fire-pro-joshi-all-star-dream-slam" to Port(
            filesHint = "your Fire Pro Joshi: All-Star Dream Slam Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Fire Pro Joshi") },
        ),
        "zen-nippon-pro-wrestling-fight-da-pon" to Port(
            filesHint = "your Zen-Nippon Pro Wrestling: Fight da Pon! Super Famicom cartridge (.sfc or .smc)",
            check = checkSnes,
            newCore = { SnesCore("Fight da Pon!") },
        ),
        "wwf-raw-1994" to Port(
            filesHint = "your WWF Raw Game Boy cartridge as a .gb file",
            check = checkGb,
            newCore = { GbCore("WWF Raw") },
        ),
        "zen-nippon-pro-wrestling-jet" to Port(
            filesHint = "your Zen-Nippon Pro Wrestling Jet Game Boy cartridge as a .gb file",
            check = checkGb,
            newCore = { GbCore("Zen-Nippon Pro Wrestling Jet") },
        ),
        "wcw-the-main-event" to Port(
            filesHint = "your WCW: The Main Event Game Boy cartridge as a .gb file",
            check = checkGb,
            newCore = { GbCore("WCW: The Main Event") },
        ),
        "american-tag-team-wrestling" to Port(
            filesHint = "your American Tag-Team Wrestling Amiga disk as an .adf file",
            check = checkAmiga,
            newCore = { AmigaCore("American Tag-Team Wrestling") },
        ),
    )

    // WrestleMania (1991): VGA (it draws in EGA modes with the VGA's colours),
    // a fast PC, PKLITE-packed. Player 1's keys: Q / A / O / P and Space; no
    // joystick (pressing fire on one starts its calibration).
    private val wrestleMania91 = DosSetup(
        speed = 8, dynamic = true, joystick = false,
        keys = intArrayOf(
            DosNative.key(DosNative.UP, 0x10), DosNative.key(DosNative.DOWN, 0x1E),
            DosNative.key(DosNative.LEFT, 0x18), DosNative.key(DosNative.RIGHT, 0x19),
            DosNative.key(DosNative.SELECT, 0x39), DosNative.key(DosNative.ESC, 0x01),
            DosNative.key(DosNative.KEY1, 0x32), DosNative.key(DosNative.KEY2, 0x21),
        ),
        controls = ControlLayout(
            up = DosNative.UP, down = DosNative.DOWN, left = DosNative.LEFT, right = DosNative.RIGHT,
            actions = listOf("FIRE" to DosNative.SELECT),
            topLeft = "ESC" to DosNative.ESC,
            topRight = "MUSIC" to DosNative.KEY1,
            rightKeys = listOf("FX" to DosNative.KEY2),
            tapMenus = true,
        ),
    )

    // European Rampage Tour: a 286 with VGA; the arrows and Space (Return also
    // picks in the menus). Its code is loaded and decrypted at run time.
    private val europeanRampage = DosSetup(
        cpu286 = true, speed = 8, dynamic = true, joystick = true,
        keys = intArrayOf(
            DosNative.key(DosNative.UP, 0x48), DosNative.key(DosNative.DOWN, 0x50),
            DosNative.key(DosNative.LEFT, 0x4B), DosNative.key(DosNative.RIGHT, 0x4D),
            DosNative.key(DosNative.SELECT, 0x39), DosNative.key(DosNative.KEY1, 0x1C),
            DosNative.key(DosNative.ESC, 0x01),
        ),
        controls = ControlLayout(
            up = DosNative.UP, down = DosNative.DOWN, left = DosNative.LEFT, right = DosNative.RIGHT,
            actions = listOf("RETURN" to DosNative.KEY1, "FIRE" to DosNative.SELECT),
            topLeft = "ESC" to DosNative.ESC,
            topRight = "RETURN" to DosNative.KEY1,
            tapMenus = true,
        ),
    )

    fun get(gameId: String): Port? = ports[gameId]
}
