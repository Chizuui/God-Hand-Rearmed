#pragma once

class PS2Runtime;

// Playable Olivia (pre-alpha, testers only: claude/playable-olivia-handoff.md). [Mods] Character=olivia
// (KAMITE_CHARACTER), Costume=dress|bunny (KAMITE_COSTUME): at boot, after body_detail (her body as it rebuilt it, so
// Money / Cash know her), her player files are made from the player's disc (olivia_player_build.h) and served in place
// of all of Gene's: his body files (every costume's) and his coat files (an empty coat). Gene's moves, God Hand and
// voice; what covers ground at her height; her own taunts and loops (idle, walk, run, back-pedal, Tension idles and,
// while the HUD's red corners show, a hurt idle / walk / run: the women's motions off the disc, at Gene's speeds for
// her height; her walks and runs hand over mid-stride), her fidget and hurt idle / fidget and a third taunt
// (resources/olivia). The camera looks at her at her height (its look point's
// height, cPlCamera +0x404, times her ratio; the camera's distance settings are the player's).
namespace kamite::olivia_player
{
    void install(PS2Runtime &runtime);
    bool active();
    float ratio(); // her height / Gene's (1 when she isn't playing)
    // Gene's motions on her skeleton (olivia_player_build): x / z x ratio(), the hips' height + hipDy, the foot targets'
    // + ankleDy (0 when she isn't playing).
    void footing(float &hipDy, float &ankleDy);
    // Strafing Tiger (K, Dec 6): which of her loops `motion` is in the player's pack, whatever the state (normal, gauge,
    // hurt): 1 walk, 2 run, 3 sprint, 4 back-pedal; 0 another motion or not playing as her.
    int loopKind(const unsigned char *rdram, unsigned int pack, unsigned int motion);
}
