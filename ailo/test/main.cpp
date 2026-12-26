#include "Testing.h"

void runAppTests();
void runDefaultApplicationTests();
void runAssetServerTests();
void runEmbeddedAssetTests();
void runTextureTests();
void runModelTests();
void runLightingTests();
void runMaterialInstanceTests();
void runTransformTests();
void runPhysicsTests();
void runSkeletonTests();
void runExprVMTests();
void runAnimGraphTests();
void runSyncTrackTests();
void runFootMarkerTests();
void runRootMotionExtractionTests();
void runRenderImportTests();
void runRenderFrameTests();
void runMoveOnlyFunctionTests();
void runInputTests();
void runLightCullingTests();
void runRenderPrepTests();

int main() {
    runAppTests();
    runDefaultApplicationTests();
    runAssetServerTests();
    runEmbeddedAssetTests();
    runTextureTests();
    runModelTests();
    runLightingTests();
    runMaterialInstanceTests();
    runTransformTests();
    runPhysicsTests();
    runSkeletonTests();
    runExprVMTests();
    runAnimGraphTests();
    runSyncTrackTests();
    runFootMarkerTests();
    runRootMotionExtractionTests();
    runRenderImportTests();
    runRenderFrameTests();
    runMoveOnlyFunctionTests();
    runInputTests();
    runLightCullingTests();
    runRenderPrepTests();

    return ailo::test::finish();
}
