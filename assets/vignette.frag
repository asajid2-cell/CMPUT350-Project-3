// Screen vignette: darkens the edges of whatever it is drawn over, leaving the centre clear. Used on
// the sky bands so the play area reads as lit from the middle. `vignetteStrength` is the darkening
// at the very edge (0 = none), and the screen centre and radius come from the sprite system so the
// falloff matches the window rather than a hardcoded 1024x768.
//
// Matches tint.frag's GLSL 1.2 style so it loads on the same driver.

uniform sampler2D texture;
uniform float vignetteStrength; // 0..1, how dark the corners become
uniform vec2  screenCentre;     // pixel centre of the window
uniform float screenRadius;     // distance from centre to a corner, in pixels

void main()
{
    vec2 uv = gl_TexCoord[0].xy;
    vec4 pixel = texture2D(texture, uv);

    // Distance from the sprite fragment to the screen centre, normalised 0..1 by the corner radius.
    vec2 fragPos = gl_FragCoord.xy;
    float dist = length(fragPos - screenCentre) / max(screenRadius, 1.0);
    // Smoothstep keeps the middle untouched and only darkens past ~65% of the way out.
    float darken = smoothstep(0.65, 1.0, dist) * clamp(vignetteStrength, 0.0, 1.0);

    gl_FragColor = vec4(pixel.rgb * (1.0 - darken), pixel.a);
}
