"""Native settings regression checks; no game files or player settings are used."""
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    directory = Path(directory)

    def build(name, extra=()):
        path = directory / (name + ('.exe' if os.name == 'nt' else ''))
        subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                       ['-std=gnu11', '-Iruntime', *extra, 'runtime/settings.c', 'runtime/nvn/gpu_caps.c',
                        'tools/test_settings.c', '-o', str(path), '-lm'],
                       cwd=ROOT, check=True)
        return path

    exe = build('settings-test')
    # The macOS gate, built on this machine too (as test_gpu_caps.py does): a Vulkan-only stored value clamps.
    gate_exe = exe if sys.platform == 'darwin' else build('settings-test-macos', ['-D__APPLE__'])
    cases = [(setting, {}, code) for setting, code in
             [('zh-CN', 'zh-Hans'), ('zh-TW', 'zh-Hant'), ('zh-Hans', 'zh-Hans'),
              ('zh-Hant', 'zh-Hant'), ('en-US', 'en-US'), ('ja', 'ja'), ('unknown', 'en-US')]]
    if sys.platform.startswith('linux'):
        for locale in ['zh_CN.UTF-8', 'zh_SG.UTF-8', 'zh-Hans', 'zh-Hans-HK', 'zh_Hans_CN', 'zh']:
            cases.append(('auto', {'LC_ALL': locale}, 'zh-Hans'))
        for locale in ['zh_TW.UTF-8', 'zh_HK.UTF-8', 'zh_MO.UTF-8', 'zh-HK', 'zh-MO',
                       'zh-Hant', 'zh-Hant-TW', 'zh_Hant_CN', 'zh_hant', 'zh_hk.UTF-8']:
            cases.append(('auto', {'LC_ALL': locale}, 'zh-Hant'))
        cases += [('auto', {'LC_MESSAGES': 'zh_HK.UTF-8', 'LANG': 'zh_CN.UTF-8'}, 'zh-Hant'),
                  ('auto', {'LANG': 'zh_MO.UTF-8'}, 'zh-Hant'),
                  ('auto', {'LC_ALL': 'zh_CN.UTF-8', 'LC_MESSAGES': 'zh_HK.UTF-8'}, 'zh-Hans'),
                  ('auto', {'LC_ALL': 'ja_JP.UTF-8'}, 'ja'), ('auto', {'LC_ALL': 'C'}, 'en-US')]
    count = 0
    # free camera: the toggle and right-stick scale round-trip; out-of-range scales clamp to 0.25..2.0
    for lines, enabled, sens in [
        (['free_cam = 1'], '1', '1.00'),
        (['free_cam = 1', 'free_cam_sens = 1.50'], '1', '1.50'),
        (['free_cam = 1', 'free_cam_sens = 5.0'], '1', '2.00'),
        (['free_cam = 1', 'free_cam_sens = 0.01'], '1', '0.25'),
        (['free_cam = 0'], '0', '1.00'),
        (['free_cam = 1', 'free_cam_sens = nan'], '1', '1.00'),
    ]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'free-cam', enabled, sens], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        saved = ini.read_text()
        for line in ('free_cam = ' + enabled, 'free_cam_sens = ' + sens):
            assert line + '\n' in saved, (lines, saved)
        count += 1
    # keyboard+mouse: both toggles default off and round-trip; sensitivity clamps to 0.25..4.0, nan -> 1.0
    for lines, camera, combat, sens in [
        ([], '0', '0', '1.00'),
        (['mouse_camera = 1', 'mouse_combat = 1'], '1', '1', '1.00'),
        (['mouse_camera = 1'], '1', '0', '1.00'),
        (['mouse_combat = 1'], '0', '1', '1.00'),
        (['mouse_sens = 1.50'], '0', '0', '1.50'),
        (['mouse_sens = 5.0'], '0', '0', '4.00'),
        (['mouse_sens = 0.01'], '0', '0', '0.25'),
        (['mouse_sens = nan'], '0', '0', '1.00'),
    ]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'mouse', camera, combat, sens], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        saved = ini.read_text()
        for line in ('mouse_camera = ' + camera, 'mouse_combat = ' + combat, 'mouse_sens = ' + sens):
            assert line + '\n' in saved, (lines, saved)
        count += 1
    # mouse combat settings: deadzone (2..32, vanilla default 4.0), diag snap (0.25..0.80, vanilla default 0.4142), rmb bash (default 0)
    for lines, dz, snap, bash in [
        ([], '4.0', '0.41', '0'),
        (['mouse_deadzone = 12.0', 'mouse_diag_snap = 0.65', 'mouse_rmb_bash = 1'], '12.0', '0.65', '1'),
        (['mouse_deadzone = 0.5', 'mouse_diag_snap = 0.10', 'mouse_rmb_bash = 2'], '2.0', '0.25', '1'),
        (['mouse_deadzone = 99.0', 'mouse_diag_snap = 1.50', 'mouse_rmb_bash = 0'], '32.0', '0.80', '0'),
        (['mouse_deadzone = 0', 'mouse_diag_snap = 0'], '4.0', '0.41', '0'),
        (['mouse_deadzone = -5', 'mouse_diag_snap = -0.2'], '4.0', '0.41', '0'),
        (['mouse_deadzone = nan', 'mouse_diag_snap = inf'], '4.0', '0.41', '0'),
    ]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'mouse-combat', dz, snap, bash], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        saved = ini.read_text()
        for line in ('mouse_deadzone = ' + dz, 'mouse_diag_snap = ' + snap, 'mouse_rmb_bash = ' + bash):
            assert line + '\n' in saved, (lines, saved)
        count += 1
    # stick deadzones (0..0.5, default 0.15), outer range (0.7..1.0, default 1.0) and the calibrated centre; the old
    # single stick_deadzone (percent) carries into both sticks when the new keys are absent
    for lines, ldz, rdz, outer, centre in [
        ([], '0.15', '0.15', '1.00', '0,0,0,0'),
        (['lstick_deadzone = 0.30', 'rstick_deadzone = 0.20', 'stick_outer_range = 0.80',
          'stick_center = 100,-200,300,-400'], '0.30', '0.20', '0.80', '100,-200,300,-400'),
        (['stick_deadzone = 25'], '0.25', '0.25', '1.00', '0,0,0,0'),
        (['lstick_deadzone = 0.40', 'stick_deadzone = 25'], '0.40', '0.15', '1.00', '0,0,0,0'),
        (['lstick_deadzone = -1', 'rstick_deadzone = 0.9', 'stick_outer_range = 0.1'],
         '0.00', '0.50', '0.70', '0,0,0,0'),
        (['lstick_deadzone = nan', 'rstick_deadzone = inf', 'stick_outer_range = nan'],
         '0.15', '0.15', '1.00', '0,0,0,0'),
    ]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'stick', ldz, rdz, outer, centre], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)),
                       check=True, capture_output=True)
        saved = ini.read_text()
        for line in ('lstick_deadzone = ' + ldz, 'rstick_deadzone = ' + rdz, 'stick_outer_range = ' + outer,
                     'stick_center = ' + centre):
            assert line + '\n' in saved, (lines, saved)
        assert '\nstick_deadzone = ' not in '\n' + saved, (lines, saved)  # (the old key is not written back)
        count += 1
    # ZR sword jab: the toggle round-trips and stays off unless the file asks for it
    for lines, enabled in [(['zr_attack = 1'], '1'), (['zr_attack = 0'], '0'), ([], '0'), (['zr_attack = 2'], '1')]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'zr-attack', enabled], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        saved = ini.read_text()
        assert 'zr_attack = ' + enabled + '\n' in saved, (lines, saved)
        count += 1
    # Lines of removed features (the run timer, LiveSplit, the LA difficulty and walk speed levers, mirror mode, the Cosmetics colours; tools/test_settings_keys.py
    # REMOVED_KEYS): an old ini loads as if they were not there - the lines around them apply, nothing is said about them
    # (no log line, no crash), and the next save drops them
    removed = ['cheat_hookshot = 1', 'no_buff_drops = 1', 'diff_damage = 2.00', 'diff_ohko = 1', 'diff_hero = 1',
               'walk_speed = 1.50', 'walk_speed_dungeons = 1', 'timer_position = right', 'timer = 1', 'livesplit = 1',
               'livesplit_host = localhost:16834', 'mirror_mode = 1', 'hide_hero_icon = 1', 'tunic = Gold', 'hearts = Pink',
               'hair = #12ab34', 'shield = Default', 'skin = Random', 'leaves = Gold', 'grass = Pink', 'sand = Random',
               'enemy_colours = seed', 'blur_removal = 1']
    for lines in [['show_fps = 1', *removed, 'zr_attack = 1'], ['show_fps = 1', 'zr_attack = 1', *removed],
                  [*removed, 'show_fps = 1', 'zr_attack = 1']]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        r = subprocess.run([str(exe), 'removed-keys'], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), capture_output=True,
                           text=True)
        assert r.returncode == 0, r.stderr
        keys = [line.split(' = ')[0] for line in removed]
        said = [line for line in (r.stdout + r.stderr).splitlines() if any(re.search(rf'\b{k}\b', line) for k in keys)]
        assert not said, said
        saved = ini.read_text()
        assert not [k for k in keys if re.search(rf'^{k} =', saved, re.M)], saved
        assert 'show_fps = 1\n' in saved and 'zr_attack = 1\n' in saved, saved
        count += 1
    # Frame rate: each value round-trips; none or an unknown one is Auto (the game's own 60 / 30)
    for lines, fps, saved_as in [(['fps = 30'], '30', '30'), (['fps = 60'], '60', '60'), (['fps = 90'], '90', '90'),
                                 (['fps = 120'], '120', '120'), (['fps = unlocked'], '-1', 'unlocked'),
                                 (['fps = auto'], '0', 'auto'), ([], '0', 'auto'), (['fps = 45'], '0', 'auto')]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'fps', fps], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        saved = ini.read_text()
        assert 'fps = ' + saved_as + '\n' in saved, (lines, saved)
        count += 1
    # Screen filter: each key round-trips (Civer = 3); none, a removed key or an unknown one is Off
    for lines, index, saved_as in [(['screen_filter = grayscale'], '1', 'grayscale'), (['screen_filter = vivid'], '2', 'vivid'),
                                   (['screen_filter = civer'], '3', 'civer'), (['screen_filter = gameboy'], '0', 'off'),
                                   ([], '0', 'off'), (['screen_filter = neon'], '0', 'off')]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'screen-filter', index], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        saved = ini.read_text()
        assert 'screen_filter = ' + saved_as + '\n' in saved, (lines, saved)
        count += 1
    for newline in ['\n', '\r\n']:
        for setting, locale, code in cases:
            ini = directory / 'test.ini'
            # (rando_seed / rando_options: LA's randomizer keys, gone - an older file still loads and drops them)
            lines = [f'language = {setting}', 'aspect = original', 'upscaler = bilinear', 'prompts = xbox',
                     'volume = 1.25', 'volume =', 'language =', 'rando_seed = X', 'rando_options = 50000-00004']
            ini.write_bytes((newline.join(lines) + newline).encode())
            env = dict(os.environ, LARECOMP_SETTINGS=str(ini), LC_ALL='', LC_MESSAGES='', LANG='C')
            env.update(locale)
            subprocess.run([str(exe), code], env=env, check=True, capture_output=True)
            saved = ini.read_text()
            expected = 'auto' if setting in ['auto', 'unknown'] else code
            assert f'language = {expected}\n' in saved
            assert 'rando_' not in saved, saved
            count += 1
    # the upscaler's default follows the GPU until the player picks one (settings_resolve_defaults). Each OS has its
    # own sharp upscaler (UPSCALE_SHARP): MetalFX on macOS, FSR 1 elsewhere; the other name is not an upscaler there.
    sharp = 'metalfx' if sys.platform == 'darwin' else 'fsr1'
    for lines, mode in [(['upscaler = auto'], 'upscaler-auto'), (['volume = 1'], 'upscaler-auto'),
                        ([f'upscaler = {sharp}'], 'upscaler-chosen')]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), mode], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True, capture_output=True)
        if mode == 'upscaler-auto':
            assert 'upscaler = auto\n' in ini.read_text()
        count += 1
    # issue #46: the start screen queues the recommended settings (it runs before the GPU is known); the game applies them
    ini = directory / 'test.ini'
    ini.write_text('recommended_pending = 1\n')
    subprocess.run([str(exe), 'recommended'], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True, capture_output=True)
    assert 'recommended_pending = 0\n' in ini.read_text()  # (applied once: saved as done)
    count += 1
    # "auto" is the best temporal engine on a High-tier card on every start (not only at the first PLAY: a player past that
    # question, a saved "auto" and an FSR 4 library installed later all get it); a named upscaler is never touched. The file
    # keeps saying what the player chose: "auto" stays "auto".
    for line, chosen in [('upscaler = auto', '0'), ('volume = 1', '0'), ('upscaler = bilinear', '1'), ('upscaler = fsr1', '1')]:
        ini.write_text(line + '\n')
        subprocess.run([str(exe), 'temporal-default', chosen], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        assert ('upscaler = auto\n' in ini.read_text()) == (chosen == '0'), (line, ini.read_text())
        count += 1
    # The macOS gate's clamp: a Vulkan-only value saved on another OS is kept (the ini is not rewritten) and MetalFX
    # runs; one line names the stored key, the table's reason text and the value used. Settings load writes it, and the
    # Metal backend's gate-time call must not repeat it. The same value runs unchanged where there is no gate.
    stored_ids = dict(bilinear=0, metalfx=1, fsr1=2, fsr=3, dlss=4, dlaa=5, fsr_aa=6)

    def clamp(binary, value):
        ini = directory / 'test.ini'
        ini.write_text(f'upscaler = {value}\n')
        r = subprocess.run([str(binary), 'upscaler-clamp', str(stored_ids[value])],
                           env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        assert ini.read_text() == f'upscaler = {value}\n', ini.read_text()  # kept as saved, not rewritten
        return [line for line in r.stderr.splitlines()
                if line.startswith('[settings] upscaler ') and ' kept: ' in line]

    for value in ('fsr', 'dlss'):
        lines = clamp(gate_exe, value)
        assert len(lines) == 1, (value, lines)  # exactly one line from the load path and the gate-time call
        assert f'upscaler {value} kept: ' in lines[0] and lines[0].endswith('using metalfx'), lines[0]
        count += 1
    for value in ('metalfx', 'bilinear'):  # the gate keeps these values: nothing to say
        assert not clamp(gate_exe, value), value
        count += 1
    if sys.platform != 'darwin':  # without the gate the same saved value runs: no line
        assert not clamp(exe, 'fsr')
        count += 1
    # likewise the resolution: Match display until the player picks one (also on integrated GPUs); a saved one is kept
    for lines, mode, saved in [(['resolution = auto'], 'res-auto', 'auto'), (['volume = 1'], 'res-auto', 'auto'),
                               (['resolution = match'], 'res-chosen', 'match'), (['resolution = 1x'], 'res-chosen', '1x'),
                               (['resolution = 75%'], 'res-chosen', '75%'), (['resolution = dynamic'], 'res-chosen', 'dynamic'),
                               (['resolution = 4x'], 'res-chosen', '2x')]:  # (3x/4x hidden in 0.8.5: clamped to 2x)
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        env = dict(os.environ, LARECOMP_SETTINGS=str(ini))
        env.pop('LARECOMP_INTEGRATED', None)
        subprocess.run([str(exe), mode], env=env, check=True, capture_output=True)
        assert f'resolution = {saved}\n' in ini.read_text(), (lines, ini.read_text())
        count += 1
    # "Reset this page" restores one page's rows to the build's defaults and nothing else
    ini = directory / 'test.ini'
    ini.write_text('\n')
    subprocess.run([str(exe), 'resets'], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True, capture_output=True)
    count += 1
    # Shadows (issue #602): Default unless the file says High, and written back the same way
    for lines, saved in [([], 'default'), (['shadows = default'], 'default'), (['shadows = high'], 'high'), (['shadows = ultra'], 'default')]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(['resolution = 1x'] + lines) + '\n')
        subprocess.run([str(exe), 'res-chosen'], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True, capture_output=True)
        assert f'shadows = {saved}\n' in ini.read_text(), (lines, ini.read_text())
        count += 1
    # Skip start screen: persisted bool round-trips, defaults off.
    ini = directory / 'test.ini'
    for desired, expected in [([], '0'), (['skip_launcher = 1'], '1')]:
        ini.write_text(''.join(line + chr(10) for line in desired))
        subprocess.run([str(exe), 'skip-launcher', expected],
                       env=dict(os.environ, LARECOMP_SETTINGS=str(ini)),
                       check=True, capture_output=True)
        assert 'skip_launcher = ' + expected + chr(10) in ini.read_text(), ini.read_text()
        count += 1
    # SS HD cheats: a toggle round-trips, the speed rows clamp to 1.00..2.00 (nan and out-of-range too)
    for lines, expected in [
        ([], ('0', '1.00', '1.00', '1.00')),
        (['cheat_stamina = 1', 'cheat_move_speed = 1.50', 'cheat_run_speed = 2.00', 'cheat_game_speed = 1.25'],
         ('1', '1.50', '2.00', '1.25')),
        (['cheat_stamina = 0', 'cheat_move_speed = 0.1', 'cheat_run_speed = 9.0', 'cheat_game_speed = nan'],
         ('0', '1.00', '2.00', '1.00')),
    ]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'ss-cheats', *expected], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        saved = ini.read_text()
        for key, value in zip(('cheat_stamina', 'cheat_move_speed', 'cheat_run_speed', 'cheat_game_speed'), expected):
            assert f'{key} = {value}\n' in saved, (lines, saved)
        count += 1

    # Texture packs: the switch defaults on, the cap defaults Full; both round-trip; a cap other than 1024/2048 is Full
    for lines, enabled, cap in [([], '1', '0'),
                                (['texpack = 0', 'texpack_max = 2048'], '0', '2048'),
                                (['texpack = 1', 'texpack_max = 1024'], '1', '1024'),
                                (['texpack_max = 512'], '1', '0')]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'texpack', enabled, cap], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        saved = ini.read_text()
        for line in ('texpack = ' + enabled, 'texpack_max = ' + cap):
            assert line + '\n' in saved, (lines, saved)
        count += 1

    # Frame generation (Off / Auto / 2..8 fixed multiplier) and the latency axis migrated from the old anti_lag
    # bool (1 = Anti-Lag 2, 0 = Off). >8 clamps to 8; a non-number reads as Off; a legacy file keeps its meaning.
    for lines, framegen, latency, saved in [
        (['framegen = 3', 'anti_lag = 1'], '3', '1',
         ('framegen = 3', 'latency = anti_lag', 'anti_lag = 1')),
        (['framegen = 9'], '8', '1', ('framegen = 8', 'latency = anti_lag')),
        (['framegen = banana'], '0', '1', ('framegen = off', 'latency = anti_lag')),
        (['framegen = 1'], '1', '1', ('framegen = auto',)),
        (['framegen = auto'], '1', '1', ('framegen = auto',)),
        (['framegen = 3x'], '3', '1', ('framegen = 3',)),
        (['anti_lag = 1'], '0', '1', ('framegen = off', 'latency = anti_lag', 'anti_lag = 1')),
        (['anti_lag = 0'], '0', '0', ('latency = off', 'anti_lag = 0')),
        (['latency = reflex'], '0', '2', ('latency = reflex', 'anti_lag = 0')),
        (['latency = anti_lag'], '0', '1', ('latency = anti_lag', 'anti_lag = 1')),
        ([], '0', '1', ('framegen = off', 'latency = anti_lag', 'anti_lag = 1')),
    ]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'framegen', framegen, latency], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)),
                       check=True, capture_output=True)
        saved_text = ini.read_text()
        for line in saved:
            assert line + '\n' in saved_text, (lines, saved_text)
        count += 1

    print(f'{count} parser, locale, upscaler / resolution default and roundtrip cases passed (LF/CRLF, empty/nonempty seeds)')
