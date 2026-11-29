"""Preview of the OPTIONS screen's overlay (text, cursor, Yes / No) over the wall, without a Windows build.

python tools/options/overlay_preview.py out.png [--size 1920x1080] [--title] [--cursor N] [--confirm N]
    [--page controls|display|graphics|interface|gameplay|sound] [--open] [--row N] [--scroll N] [--set Section.Key=Value ...]
    [--menu western|japanese|classic] [--prompts xbox|playstation|nintendo|steam|keys] [--switch FROM:DIR:T]
    [--page mapping [--line PLACE] [--swap A:B ...] [--extra PLACE=VALUE ...] [--paddles 0|2|4] [--readonly] [--drum TURN] [--armed reset]
                    [--r3-turn]]
    [--lit N] [--lit-hint confirm|cancel|prev|next|back] [--mouse] [--targets]

Builds tools/options/overlay_preview.cpp (g++, the repo's ImGui) with the DLL's own drawing code cut from HostStubs.cpp,
crops resources/options/wall.jpg to the size's shape and draws options_overlay.cpp's list over it. The pages are the
game's own (options_pages.cpp from the shared settings list over the repo's GHR.ini; --set changes a value, e.g.
--set Game.ControlStyle=modern). --row is the page row (headers count). --menu / --prompts pick the confirm / cancel
hints' buttons (the default bindings: cross / circle / triangle on the bottom / right / top buttons, keys K / L / I).
--page mapping: CONTROLS > BUTTON MAPPING (mapping_page.cpp) for the --prompts set's pad over the repo's GHR.ini;
--line the selected button (south, east, l1, select, l4 ...), --swap exchanges two buttons' actions, --extra sets what
Select or a paddle holds, --paddles the paddles the controller reports, --readonly shows a launcher layout, --r3-turn
gives Modern: Hold's R3 the single-press turn (with --set Game.ControlStyle=hold).
--page keys: the keyboard's BUTTON MAPPING (keys_page.cpp) with the default layout's keys; --keys-row the selected row,
--keys-mode capture / reset, --keys-label Key=Label (Cross=J) over the defaults; use --prompts keys for its hints.
PRESETS (the list's cursor on it, its carousel beside / instead of the list): set KAMITE_PREVIEW_PRESETS="N[:inuse[:ask[:dir[:t]]]]"
(N 0..3 Classic..Sleazy Mode, 4 Custom; dir / t a turn under way) and KAMITE_PREVIEW_PRESET_ART=<dir of NN.png + NN.png.rgba>.
KAMITE_PREVIEW_KBM=1: the pages' keyboard & mouse rows (the device in use), not the controller's.
The mouse (K, Nov 29): --lit lights a list row, --lit-hint a hint, --mouse shows "< BACK"; --targets outlines what the mouse can point at (parts
yellow, rows' bands cyan, hints magenta) and checks each against what was drawn (stderr: TARGET lines, "problems N").
Needs Pillow.
"""
import argparse, hashlib, os, re, shutil, struct, subprocess, tempfile
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
IMGUI = os.path.join(ROOT, 'thirdparty/pcsx2/3rdparty/imgui')

def build(work):
    """The preview program, built once per state of its sources (kept in the temp folder, keyed by their contents)."""
    stubs = open(os.path.join(ROOT, 'thirdparty/pcsx2-gs/compat/HostStubs.cpp')).read()
    m = re.search(r"// --- the port's own screen \(pcsx2gs_set_screen\).*?(?=// The port's overlays \(the host loop)", stubs, re.S)
    sources = [os.path.join(ROOT, 'tools/options/overlay_preview.cpp')] + \
              [os.path.join(ROOT, 'src/kamite', f) for f in ('options_overlay.cpp', 'options_overlay.h', 'options_pages.cpp',
                                                             'options_pages.h', 'settings_table.cpp', 'settings_table.h',
                                                             'ini_file.cpp', 'mapping_page.cpp', 'mapping_page.h',
                                                             'keys_page.cpp', 'keys_page.h', 'presets.cpp', 'presets.h',
                                                             'help_font_widths.inc')]
    key = hashlib.sha1(m.group(0).encode() + b''.join(open(f, 'rb').read() for f in sources)).hexdigest()[:16]
    cached = os.path.join(tempfile.gettempdir(), 'overlay_preview_' + key)
    if os.path.exists(cached):
        return cached
    open(os.path.join(work, 'screen_snippet.inc'), 'w').write(m.group(0))
    exe = os.path.join(work, 'overlay_preview')
    subprocess.check_call(['g++', '-std=c++20', '-O2', '-DIMGUI_USER_CONFIG="pcsx2gs_imconfig.h"', '-I' + work,
                           '-I' + os.path.join(ROOT, 'thirdparty/pcsx2-gs/compat'), '-I' + os.path.join(IMGUI, 'include'),
                           '-I' + os.path.join(ROOT, 'thirdparty/pcsx2-gs/include'), '-I' + os.path.join(ROOT, 'src'),
                           '-I' + os.path.join(ROOT, 'runtime/ps2xRuntime/include'),
                           '-o', exe, os.path.join(ROOT, 'tools/options/overlay_preview.cpp')] +
                          [os.path.join(ROOT, 'src/kamite', f) for f in ('options_overlay.cpp', 'options_pages.cpp',
                                                                         'settings_table.cpp', 'ini_file.cpp',
                                                                         'mapping_page.cpp', 'keys_page.cpp', 'presets.cpp')] +
                          [os.path.join(IMGUI, 'src', f) for f in ('imgui.cpp', 'imgui_draw.cpp', 'imgui_widgets.cpp', 'imgui_tables.cpp')])
    shutil.copyfile(exe, cached)
    os.chmod(cached, 0o755)
    return cached

# The default bindings' cross, circle and triangle in each set (prompt_hd.cpp's tables: Nintendo by place).
HINT_ART = {'xbox': ('xbox360', '360_A', '360_B', '360_Y', '360_LB', '360_RB'),
            'playstation': ('ps3', 'PS3_Cross', 'PS3_Circle', 'PS3_Triangle', 'PS3_L1', 'PS3_R1'),
            'nintendo': ('switch', 'Switch_B', 'Switch_A', 'Switch_X', 'Switch_LB', 'Switch_RB'),
            'steam': ('steamdeck', 'SteamDeck_A', 'SteamDeck_B', 'SteamDeck_Y', 'SteamDeck_L1', 'SteamDeck_R1'),
            # The keyboard in menus (K, Nov 16): its fixed keys, whatever the menu style (see hint_paths).
            'keys': ('keyboard', 'Enter_Key_Light', 'Esc_Key_Light', 'Esc_Key_Light', 'Q_Key_Light', 'E_Key_Light')}

def title_letters():
    """Each title's letters (alpha over half, as options_screen measures them): name:left:right;..."""
    out = []
    for name in ('presets', 'controls', 'display', 'graphics', 'interface', 'gameplay', 'sound'):
        im = Image.open(os.path.join(ROOT, 'resources/options', 'title_%s.png' % name)).convert('RGBA')
        box = im.getchannel('A').point(lambda a: 255 if a > 127 else 0).getbbox()
        if box:
            out.append('%s:%d:%d' % (name, box[0], box[2]))
    return ';'.join(out)

def hint_paths(work, menu, prompts):
    folder, cross, circle, triangle, l1, r1 = HINT_ART[prompts]
    def path(name):
        out = os.path.join(work, name + '.png')
        im = Image.open(os.path.join(ROOT, 'resources/prompts/xelu', folder, name + '.png')).convert('RGBA')
        open(out + '.rgba', 'wb').write(struct.pack('<II', *im.size) + im.tobytes())
        return out
    shoulders = [path(l1), path(r1)]
    if prompts == 'keys':  # Enter confirms, Esc goes back in every menu style
        return [path(cross), '', path(circle)] + shoulders
    if menu == 'japanese':
        return [path(circle), '', path(cross)] + shoulders
    if menu == 'classic':
        return [path(cross), path(circle), path(triangle)] + shoulders
    return [path(cross), '', path(circle)] + shoulders

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('--size', default='1920x1080')
    ap.add_argument('--title', action='store_true', help='the title screen\'s list (else the pause\'s)')
    ap.add_argument('--cursor', type=int, default=0)
    ap.add_argument('--confirm', type=int, default=-1, help='row asking Yes / No')
    ap.add_argument('--page', choices=['controls', 'display', 'graphics', 'interface', 'gameplay', 'sound', 'mapping', 'keys'], help='the mockup page beside the list (or open)')
    ap.add_argument('--keys-mode', choices=['browse', 'capture', 'reset'], default='browse', help='keys: what is armed')
    ap.add_argument('--keys-row', type=int, default=0, help='keys: the selected row')
    ap.add_argument('--keys-label', action='append', default=[], help='keys: Key=Label over the defaults (Cross=J)')
    ap.add_argument('--line', default='', help='mapping: the selected button')
    ap.add_argument('--swap', action='append', default=[], help='mapping: A:B exchanges two buttons\' actions')
    ap.add_argument('--extra', action='append', default=[], help='mapping: PLACE=none|quicksave|quickload|saveload|PLACE '
                    '(Select or a paddle: l4 r4 l5 r5; a place = a copy of the action that sits there by default)')
    ap.add_argument('--paddles', type=int, default=0, choices=[0, 2, 4], help='mapping: the back paddles the controller has')
    ap.add_argument('--r3-turn', action='store_true', help="mapping: Modern: Hold's R3 turns ([Pad1] R3QuickTurn=1)")
    ap.add_argument('--readonly', action='store_true', help='mapping: a layout set in the launcher')
    ap.add_argument('--drum', default='', help='mapping: the drum open on --line, turned this far (0 = on its own action, 1.5 ...)')
    ap.add_argument('--armed', choices=['', 'reset'], default='', help='mapping: a second press waited for')
    ap.add_argument('--open', action='store_true', help='the cursor in the page')
    ap.add_argument('--row', type=int, default=1, help="the page's cursor row")
    ap.add_argument('--scroll', type=int, default=0)
    ap.add_argument('--set', action='append', default=[], help='Section.Key=Value over the repo\'s GHR.ini')
    ap.add_argument('--switch', default='', help='FROM:DIR:T, an L1 / R1 title switch (e.g. DISPLAY:1:0.3)')
    ap.add_argument('--menu', choices=['western', 'japanese', 'classic'], default='western')
    ap.add_argument('--prompts', choices=sorted(HINT_ART), default='xbox')
    ap.add_argument('--lit', type=int, default=-1, help='mouse: the list row it lights')
    ap.add_argument('--lit-hint', choices=['', 'confirm', 'cancel', 'prev', 'next', 'back'], default='', help='mouse: the hint it lights')
    ap.add_argument('--mouse', action='store_true', help='the mouse in use: "< BACK" in the top-left corner')
    ap.add_argument('--targets', action='store_true', help="mouse: outline what it can point at, checked (stderr)")
    ap.add_argument('--line-hints', type=int, default=None, metavar='LIT',
                    help="the Techniques screen's hint lines as ours, alone (LIT: the line pointed at, -1 none)")
    a = ap.parse_args()
    w, h = map(int, a.size.split('x'))
    work = tempfile.mkdtemp()
    exe = build(work)
    wall = Image.open(os.path.join(ROOT, 'resources/options/wall.jpg')).convert('RGB')
    cw = min(wall.width, int(wall.height * w / h))
    x = (wall.width - cw) // 2
    raw_in, raw_out = os.path.join(work, 'wall.rgb'), os.path.join(work, 'out.rgb')
    open(raw_in, 'wb').write(wall.crop((x, 0, x + cw, wall.height)).resize((w, h), Image.LANCZOS).tobytes())
    title = work  # the titles' folder: each title_<name>.png handed over as raw RGBA
    for name in os.listdir(os.path.join(ROOT, 'resources/options')):
        if name.startswith('title_') and name.endswith('.png'):
            im = Image.open(os.path.join(ROOT, 'resources/options', name)).convert('RGBA')
            open(os.path.join(work, name) + '.rgba', 'wb').write(struct.pack('<II', *im.size) + im.tobytes())
    bars = []
    for name in ('scroll_track', 'scroll_thumb', 'slider_fill'):
        path = os.path.join(work, name + '.png')
        im = Image.open(os.path.join(ROOT, 'resources/options', name + '.png')).convert('RGBA')
        open(path + '.rgba', 'wb').write(struct.pack('<II', *im.size) + im.tobytes())
        bars.append(path)
    fonts = os.path.join(ROOT, 'resources/fonts')
    page = {'controls': 0, 'display': 1, 'graphics': 2, 'interface': 3, 'gameplay': 4, 'sound': 5, 'mapping': 0, 'keys': 0}.get(a.page, -1)
    env = dict(os.environ, KAMITE_PREVIEW_HINTS='|'.join(hint_paths(work, a.menu, a.prompts)),
               KAMITE_PREVIEW_TITLES=title_letters(), KAMITE_PREVIEW_SWITCH=a.switch,
               KAMITE_PREVIEW_MOUSE='%d|%s|%d|%d' % (a.lit, a.lit_hint, 1 if a.targets else 0,
                                                     1 if a.mouse or a.lit_hint == 'back' else 0))
    if a.line_hints is not None:
        folder = HINT_ART[a.prompts][0]
        triggers = {'xbox360': ('360_LT', '360_RT'), 'ps3': ('PS3_L2', 'PS3_R2'), 'switch': ('Switch_LT', 'Switch_RT'),
                    'steamdeck': ('SteamDeck_L2', 'SteamDeck_R2'), 'keyboard': ('0_Key_Light', '4_Key_Light')}[folder]
        def art(name):
            out = os.path.join(work, name + '.png')
            im = Image.open(os.path.join(ROOT, 'resources/prompts/xelu', folder, name + '.png')).convert('RGBA')
            open(out + '.rgba', 'wb').write(struct.pack('<II', *im.size) + im.tobytes())
            return out
        hp = hint_paths(work, a.menu, a.prompts)
        env['KAMITE_PREVIEW_LINE_HINTS'] = '|'.join([str(a.line_hints), hp[0], hp[1], hp[2], art(triggers[0]), art(triggers[1])])
    menu = {'western': 'western', 'japanese': 'japanese', 'classic': 'classic'}[a.menu]
    a.set.insert(0, 'Game.MenuButtons=' + menu)  # the page's menu words follow it (a --set wins)
    if a.page == 'mapping':
        folder = {'xbox': 'xbox360', 'playstation': 'ps3', 'nintendo': 'switch', 'steam': 'steamdeck', 'keys': 'xbox360'}[a.prompts]
        pad = {'ps3': 'playstation', 'switch': 'nintendo', 'steamdeck': 'steam'}.get(folder, 'xbox')
        art_dir = os.path.join(work, 'resources/options/mapping')
        os.makedirs(art_dir, exist_ok=True)
        src = os.path.join(ROOT, 'resources/options/mapping')
        for name in os.listdir(src):
            if name.endswith('.txt'):
                open(os.path.join(art_dir, name), 'w').write(open(os.path.join(src, name)).read())
            elif name.endswith('.png'):
                im = Image.open(os.path.join(src, name)).convert('RGBA')
                open(os.path.join(art_dir, name) + '.rgba', 'wb').write(struct.pack('<II', *im.size) + im.tobytes())
        icons = os.path.join(work, 'resources/prompts/xelu', folder)
        os.makedirs(icons, exist_ok=True)
        for name in os.listdir(os.path.join(ROOT, 'resources/prompts/xelu', folder)):
            im = Image.open(os.path.join(ROOT, 'resources/prompts/xelu', folder, name)).convert('RGBA')
            open(os.path.join(icons, name) + '.rgba', 'wb').write(struct.pack('<II', *im.size) + im.tobytes())
        env['KAMITE_PREVIEW_MAPPING'] = '|'.join([work, os.path.join(art_dir, 'pad_%s.txt' % pad), folder, a.line,
                                                  '1' if a.readonly else '0', ','.join(a.swap), ';'.join(a.extra), a.drum, a.armed,
                                                  str(a.paddles), '1' if a.r3_turn else '0'])
    if a.page == 'keys':
        art_dir = os.path.join(work, 'resources/options/mapping')
        os.makedirs(art_dir, exist_ok=True)
        src = os.path.join(ROOT, 'resources/options/mapping')
        for name in os.listdir(src):
            if name.endswith('.png'):
                im = Image.open(os.path.join(src, name)).convert('RGBA')
                open(os.path.join(art_dir, name) + '.rgba', 'wb').write(struct.pack('<II', *im.size) + im.tobytes())
        icons = os.path.join(work, 'resources/prompts/xelu/keyboard')
        os.makedirs(icons, exist_ok=True)
        for name in os.listdir(os.path.join(ROOT, 'resources/prompts/xelu/keyboard')):
            if name.endswith('.png'):
                im = Image.open(os.path.join(ROOT, 'resources/prompts/xelu/keyboard', name)).convert('RGBA')
                open(os.path.join(icons, name) + '.rgba', 'wb').write(struct.pack('<II', *im.size) + im.tobytes())
        env['KAMITE_PREVIEW_KEYS'] = '|'.join([art_dir, icons, str(a.keys_row), a.keys_mode, ';'.join(a.keys_label)])
    subprocess.check_call([exe, raw_in, str(w), str(h), raw_out, '0' if a.title else '1', str(a.cursor), str(a.confirm),
                           os.path.join(fonts, 'ArchivoNarrow-SemiBold.ttf'),
                           os.path.join(fonts, 'DejaVuSans-Bold.ttf'), title] + bars[:2] +
                          [str(page), '1' if a.open else '0', str(a.row), str(a.scroll), bars[2],
                           os.path.join(ROOT, 'GHR.ini')] + a.set, env=env)
    Image.frombytes('RGB', (w, h), open(raw_out, 'rb').read()).save(a.out)

if __name__ == '__main__':
    main()
