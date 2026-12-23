#!/usr/bin/env python3
"""Generate assets/config_menu/cheats.rml from the cheat table in src/game/cheats.cpp."""
import re, sys
src = open(sys.argv[1]).read()
cheats = re.findall(r'\{ "([a-z_]+)",\s+"([^"]+)",\s+"([^"]+)",', src)
out = ['''<template name="config-menu__cheats">
    <head>
    </head>
    <body>
        <form class="config__form" id="conf-cheats__form">
            <div class="config__hz-wrapper" id="conf-cheats__hz-wrapper">
                <div class="config__wrapper" data-event-mouseout="set_cur_config_index(-1)" id="conf-cheats__wrapper">
                    <p class="config-option__title" style="margin-bottom: 12dp;">
                        <b>Note:</b> cheats write to the game's memory every frame while they are on. Turning one off stops it, but anything it already changed (ammo, health) stays until the game changes it back.
                    </p>
''']
n = len(cheats)
for i, (key, title, desc) in enumerate(cheats):
    up_on = '#tab_cheats' if i == 0 else '#%s_enabled' % cheats[i-1][0]
    up_off = '#tab_cheats' if i == 0 else '#%s_disabled' % cheats[i-1][0]
    dn_on = '#%s_enabled' % cheats[i+1][0] if i + 1 < n else '#%s_enabled' % key
    dn_off = '#%s_disabled' % cheats[i+1][0] if i + 1 < n else '#%s_disabled' % key
    out.append(f'''
                    <!-- {title} -->
                    <div class="config-option" data-event-mouseover="set_cur_config_index({i})" id="conf-cheats__{key}">
                        <label class="config-option__title">{title}</label>
                        <div class="config-option__list">
                            <input type="radio" data-event-blur="set_cur_config_index(-1)" data-event-focus="set_cur_config_index({i})"
                                name="{key}_mode" data-checked="{key}_mode" value="On" id="{key}_enabled"
                                style="nav-up: {up_on}; nav-down: {dn_on}" />
                            <label class="config-option__tab-label" for="{key}_enabled">On</label>
                            <input type="radio" data-event-blur="set_cur_config_index(-1)" data-event-focus="set_cur_config_index({i})"
                                name="{key}_mode" data-checked="{key}_mode" value="Off" id="{key}_disabled"
                                style="nav-up: {up_off}; nav-down: {dn_off}" />
                            <label class="config-option__tab-label" for="{key}_disabled">Off</label>
                        </div>
                    </div>''')
out.append('''
                </div>
                <!-- Descriptions -->
                <div class="config__wrapper">''')
for i, (key, title, desc) in enumerate(cheats):
    out.append(f'''
                    <p data-if="cur_config_index == {i}">{desc}</p>''')
out.append('''
                </div>
            </div>
        </form>
    </body>
</template>
''')
open(sys.argv[2], 'w').write(''.join(out))
print(len(cheats), 'cheats')
