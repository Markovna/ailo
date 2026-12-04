vec4 evaluateMaterial(const MaterialInputs material) {
    vec4 color = material.baseColor;
#if !defined(BLEND_MODE_OPAQUE)
    color.rgb *= color.a;
#endif
    return color;
}
