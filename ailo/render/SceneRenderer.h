#pragma once

namespace ailo {

class SceneRenderer {
public:
    virtual ~SceneRenderer() = default;

    virtual void render() = 0;
};

}
