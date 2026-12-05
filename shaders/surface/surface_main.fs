void main() {
    computeShadingParams();

    MaterialInputs inputs;
    initMaterial(inputs);
    material(inputs);

#if defined(BLEND_MODE_MASKED)
    if (inputs.baseColor.a < getMaskThreshold()) {
        discard;
    }
#endif

    outColor = evaluateMaterial(inputs);
#if defined(BLEND_MODE_MASKED)
    outColor.a = 1.0;
#endif
}
