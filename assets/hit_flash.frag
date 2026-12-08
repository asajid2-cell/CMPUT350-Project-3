// Damage flash: pushes the sprite's colour toward a bright flash when the player is hit, then
// fades back as the effect timer runs out. The sprite system sets `tintColor` (white = no shot,
// red-ish = just hit) and `flashStrength` (0 = off, 1 = full) from the entity's HitFlashComponent.
//
// Kept as plain GLSL 1.2 to match tint.frag, so it loads on the same driver the lab machines use.

uniform sampler2D texture;
uniform vec4 tintColor;      // multiplied over the sampled pixel
uniform float flashStrength; // how far to push toward white, 0..1

void main()
{
    vec4 pixel = texture2D(texture, gl_TexCoord[0].xy);
    // The raw sprite, tinted (this already carries flashStrength in its alpha use below), then
    // lerped toward solid white so a fresh hit reads as a white flash rather than just a tint.
    vec4 tinted = pixel * tintColor;
    vec3 flash = vec3(1.0, 0.85, 0.85);
    vec3 rgb = mix(tinted.rgb, flash, clamp(flashStrength, 0.0, 1.0));
    gl_FragColor = vec4(rgb, tinted.a);
}
