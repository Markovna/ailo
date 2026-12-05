void main() {
#if defined(BLEND_MODE_MASKED)
    computeShadingParams();

    MaterialInputs inputs;
    initMaterial(inputs);
    material(inputs);

    if (inputs.baseColor.a < getMaskThreshold()) {
        discard;
    }
#endif
}
