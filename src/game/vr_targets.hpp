#pragma once

#include <memory>
#include <string>

namespace dw4::engine {
struct Mat4;
}

namespace dw4::game {

// Two single-sample textures for the compositor. All calls, including shutdown,
// belong on the render thread with the owning OpenGL context current.
class VrTargets {
public:
    VrTargets();
    ~VrTargets();
    VrTargets(const VrTargets&) = delete;
    VrTargets& operator=(const VrTargets&) = delete;

    bool init(int width, int height);
    void bind(int index);
    unsigned texture(int index) const;
    void unbind();

    // Capture the finished window once before swapping. Each eye then sees
    // the same picture on a screen fixed in the recentered tracking space.
    void capture(int window_width, int window_height);
    void panel(const engine::Mat4& clip, float aspect);
    void mirror(int window_width, int window_height);
    bool dump(int index, const std::string& filename);
    void shutdown();

private:
    void quad(const engine::Mat4& clip, unsigned image, int width, int height, float half_width, float half_height);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dw4::game
