// Apparent solar disc. All directions are unit vectors in world space.
#ifndef MJ_SOLAR_INCLUDED
#define MJ_SOLAR_INCLUDED
// Use chord length to retain precision in the narrow penumbra.
// Match the native NEBO camera's disc and soft inner aureole.
float mjSolarProfile(float radius) {
    float disc=1.-smoothstep(.00345,.00625,radius);
    float aureole=exp(-1650.*radius*radius)*(1.-smoothstep(.055,.075,radius));
    return disc+(2.1/23.)*aureole;
}
float mjSolarBeam(float altitudeSin,float column,float veil) {
    // Attenuate the beam, not the diffuse sky. No direct beam below the horizon.
    return smoothstep(0.,.00625,altitudeSin)*exp(-2.85*saturate(column)-.43*saturate(veil));
}
#endif
