#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <glad/gl.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include "render/ambient_occlusion.hpp"
#include "render/camera.hpp"
#include "render/gl_handle.hpp"
#include "render/lighting.hpp"
#include "render/monster_art.hpp"
#include "render/shadow_map.hpp"
#include "render/texture_image.hpp"
#include "render/viewport.hpp"
#include "world/door.hpp"
#include "world/item_pile.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"
#include "world/world.hpp"

namespace manifold {

/// Options of Renderer::draw() for inspecting a level.
struct DrawOptions {
    bool lighting = true;  ///< If false, surfaces have their plain texture colors, without lights or shadows.
    /// Triangles drawn in one bright color on top of everything, e.g. build_arrow(), or none.
    std::span<const glm::vec3> marker;
    /// If set, the world and the flames above this height are left out, so a camera above can see into a
    /// layer. Where solids are cut open, their insides are drawn in a dark color. Shadows don't change.
    std::optional<float> cut_height;
    float shadow_bias = kShadowBias;  ///< See kShadowBias.
    bool shadow_midpoint = true;      ///< See ShadowSettings::midpoint.
    /// How ambient occlusion darkens the ambient light. It is left out for cutaways and without lighting or ambient
    /// light.
    AmbientOcclusionSettings ambient_occlusion;
    /// If true, the world shows only how much ambient light arrives, in grey, where ambient occlusion is computed.
    bool ambient_occlusion_only = false;
};

/// What the last Renderer::draw() did, e.g. to show it in the debug overlay.
struct RenderStats {
    std::size_t lights = 0;             ///< Lights drawn.
    std::size_t shadowed_lights = 0;    ///< Lights drawn that have a shadow map.
    std::size_t shadow_maps_drawn = 0;  ///< Shadow maps drawn (again) before the picture.
    /// Triangles of the world, the chests, the torch handles and the doors, counted once also when they are drawn
    /// more than once, e.g. in the depth pre-pass.
    std::size_t triangles = 0;
};

/// The pictures of one type of monsters, as the renderer draws them, see Renderer.
struct MonsterTexture {
    GlTexture texture;       ///< The pictures, as the layers of an array texture.
    MonsterSprites sprites;  ///< Which picture of `texture` is shown when.
    std::size_t layers = 0;  ///< How many pictures `texture` holds.
    int width = 1;           ///< The width of the pictures, in pixels.
    int height = 1;          ///< Their height.
};

/// Draws the world, the torch flames, the bags of items on the floor and the water with OpenGL, with shadows from the
/// lights that cast them.
///
/// Each light with a `shadow_id` gets a cube shadow map, which is kept for later frames as long as the
/// light is drawn often enough, see ShadowCache. Lights and the world must therefore not move. A map is
/// drawn again when the range of its light changes.
///
/// Needs a current OpenGL 4.1 core context, see Window for its whole lifetime.
class Renderer {
public:
    /// One flame, as uploaded to the GPU for kFlameVertexShader in renderer.cpp.
    struct FlameInstance {
        glm::vec3 bottom;    ///< Center of the flame's bottom edge, see Torch::flame_bottom().
        float phase;         ///< See torch_phase().
        std::int32_t flame;  ///< The TorchFlame, as an index into the color arrays of kFlameFragmentShader.
    };

    /// Compiles the shaders and uploads the meshes of the world, its texture and the flames to the GPU.
    ///
    /// The world, with the chests (see build_chest_mesh()), casts shadows, see build_world_mesh() and
    /// build_shadow_faces(), and so do the door halves (see build_door_mesh()), which are lit like the world, with the
    /// texture of make_door_texture() for the world's door look. Torches and the exit don't: torch handles (see
    /// build_torch_mesh()), flames and the exit (see build_exit_mesh()) are only drawn. Torch i flickers with
    /// torch_phase(i). The exit spins (see exit_spin_angle()), and is painted as an animated, partly see-through portal
    /// that pulses with its light (see exit_pulse()).
    ///
    /// The bags of piles of items are sprites (see BagView) of the pictures `bags`, lit like the world, as round
    /// objects, with its shadows. They cast none. So are monsters, upright, each with the pictures of `monsters` for
    /// its type, see monster_views().
    ///
    /// \param world   The world to draw. Only its geometry is copied, so it doesn't need to outlive the
    ///                renderer.
    /// \param texture The texture of all surfaces, repeated as the mesh's texture coordinates say.
    /// \param bags    The picture of a bag of items of each size of ItemPileConfig::bags, see
    ///                scale_to_texel_density(), with a transparent background: their pixels less than half opaque are
    ///                left out. A bag of a size beyond them has the last.
    /// \param monsters The pictures and animations of each type of monsters, in the order of MonsterType, with a
    ///                transparent background like the bags, see load_monster_arts(). Monsters of a type beyond them
    ///                aren't drawn.
    /// \throws std::runtime_error if a shader fails to compile or link.
    Renderer(const World& world, const Image& texture, std::span<const Image> bags,
             std::span<const MonsterArt> monsters);
    ~Renderer() = default;
    // Not movable, since what is left would still have the counts of the buffers that it lost.
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    Renderer(Renderer&&) = delete;
    Renderer& operator=(Renderer&&) = delete;

    /// Draws the shadow maps that are missing, then clears the bound framebuffer to black and draws the world,
    /// the doors, the bags, the monsters, the flames, the water surface, the exit and the marker.
    ///
    /// With water, everything is seen through the water between it and the camera, see through_water(): tinted blue and
    /// faded into the color of the water, which water_fog_color() lights by the lights around the camera. The surface
    /// is a see-through rectangle over the level's bounds, lit as the world, nearly opaque from below. The exit, also
    /// see-through, is drawn before the surface if its center is on the other side of it from the camera, and after it
    /// otherwise.
    ///
    /// Without a cutaway, the depth of the world and the doors is drawn first, so that the lighting, which is most of
    /// the work, runs only for the surfaces that are seen.
    ///
    /// \param camera   Where the world is seen from.
    /// \param lighting The lights to use. Lights after the first kMaxLights are left out.
    /// \param viewport Part of the framebuffer to draw into. The rest stays black.
    /// \param time     Seconds since the start of the game, which animates the flames.
    /// \param doors    How far each door of the world is open, see Game::doors(). Doors without a state are drawn
    ///                 closed.
    /// \param bags     The bags of the piles of items, see Game::bag_views().
    /// \param monsters The monsters, see Game::monsters(): each with the picture that monster_views() chooses for the
    ///                 camera, all white while Monster::hit_flash lasts. Dead monsters are drawn only until then, see
    ///                 Monster::shown().
    /// \param water    The height of the water surface, or nothing if the level has no water, see
    ///                 Level::water_level.
    /// \param torches_out The indices into World::torches() of the torches whose flames aren't drawn, see
    ///                    Game::torches_out(). Their handles still are.
    /// \param options  Options for inspecting the level.
    void draw(const Camera& camera, const Lighting& lighting, const Viewport& viewport, float time,
              std::span<const DoorState> doors, std::span<const BagView> bags, std::span<const Monster> monsters,
              std::optional<float> water, std::span<const std::size_t> torches_out, const DrawOptions& options = {});

    /// What the last call of draw() did.
    const RenderStats& stats() const { return stats_; }

private:
    /// Uploads the flames of the torches that burn into flame_buffer_ if `torches_out` changed since the last upload.
    void update_flames(std::span<const std::size_t> torches_out);

    /// What the shaders need to show the water, see use_with_water().
    struct WaterUniforms {
        glm::vec3 eye{0.0f};  ///< Where the camera is.
        float level = 0.0f;   ///< Height of the surface, far below the level without water.
        glm::vec3 fog{0.0f};  ///< See water_fog_color().
    };

    /// Draws the exit, if the level has one, blended over what is drawn already. Leaves GL_CLIP_DISTANCE0 as it
    /// is, so the exit is cut like the rest.
    ///
    /// Changes the current program and the bound vertex array.
    void draw_exit(const Camera& camera, const glm::mat4& view_projection, float time, const DrawOptions& options);

    /// Draws the bags and the monsters, as kSpriteVertexShader says, with the lights and the shadow maps that draw()
    /// bound.
    ///
    /// Changes the current program, the bound vertex array, the buffer bound to GL_ARRAY_BUFFER and the texture bound
    /// to GL_TEXTURE_2D_ARRAY.
    void draw_sprites(const Camera& camera, const glm::mat4& view_projection, std::span<const BagView> bags,
                      std::span<const Monster> monsters, const Lighting& lighting, const DrawOptions& options) const;

    /// Draws the water surface at `water_uniforms_`, blended over what is drawn already, with the lights and the shadow
    /// maps that draw() bound. Leaves GL_CLIP_DISTANCE0 as it is, so the surface is cut like the rest.
    ///
    /// Changes the current program and the bound vertex array.
    void draw_water(const glm::mat4& view_projection, const Lighting& lighting, float time,
                    const DrawOptions& options) const;

    /// Gives `program` the uniforms of water_functions() in renderer.cpp from `water_uniforms_`. Changes the current
    /// program to it.
    void use_with_water(GLuint program) const;

    /// Uploads the door halves again if a door has moved since they were last uploaded.
    ///
    /// The shadow maps that see a door that moved are marked to be drawn again, see light_reaches_door().
    void update_doors(std::span<const DoorState> doors);

    /// Gives each light that casts shadows a shadow map, and draws the maps that are new, whose light's range
    /// changed, or that update_doors() marked. All maps are drawn again when `midpoint` changes.
    ///
    /// Changes the viewport, the current program, the bound vertex array and, if any map is drawn, what
    /// draw_shadow_face() changes. The framebuffer that was bound before is bound again at the end, and back faces are
    /// culled.
    ///
    /// Also counts the maps drawn in `stats_`.
    ///
    /// \param lights   The lights.
    /// \param midpoint See ShadowSettings::midpoint.
    /// \return The shadow map slot of each of the first kMaxLights lights, if it has one.
    std::vector<std::optional<std::size_t>> update_shadow_maps(std::span<const PointLight> lights, bool midpoint);

    /// Draws one face of a light's cube shadow map.
    ///
    /// Changes the bound framebuffer and its depth attachment, the current program, the bound vertex array and the
    /// culled faces, and leaves culling of front faces on unless `midpoint`. With `midpoint`, it also makes texture
    /// unit 0 active, binds `shadow_scratch_` to its GL_TEXTURE_2D_ARRAY, and leaves the depth function GL_LESS, which
    /// it must be before.
    ///
    /// \param light    The light.
    /// \param layer    The layer of `shadow_maps_` to draw into: the slot times kCubeFaces, plus `face`.
    /// \param face     The face, in [0, kCubeFaces), see cube_face_view_projection().
    /// \param midpoint See ShadowSettings::midpoint.
    void draw_shadow_face(const PointLight& light, GLint layer, int face, bool midpoint);

    /// Draws what casts shadows into the depth attachment of the bound framebuffer, with the shadow program in use:
    /// the world with the chests, the faces from build_shadow_faces() and the door halves.
    void draw_shadow_casters();

    GlProgram program_;
    AmbientOcclusion ambient_occlusion_;  ///< Darkens the ambient light of the world, see DrawOptions.
    GlVertexArray vertex_array_;
    GlBuffer vertex_buffer_;
    /// Vertices of the world and the chests, which come first in the vertex buffer.
    GLsizei world_vertex_count_ = 0;
    GLsizei vertex_count_ = 0;  ///< Vertices of the world, the chests and the torch handles.
    /// Vertices of build_shadow_faces(), which come after the torch handles.
    GLsizei shadow_face_vertex_count_ = 0;
    GlTexture texture_;
    GlBuffer light_buffer_;  ///< Uniform buffer with the lights, filled on every draw.
    GlProgram flame_program_;
    GlVertexArray flame_vertex_array_;
    GlBuffer flame_buffer_;                 ///< One FlameInstance per torch that burns.
    GLsizei flame_count_ = 0;               ///< How many flames flame_buffer_ holds.
    std::vector<FlameInstance> flames_;     ///< The flame of each torch of the world, in its order.
    std::vector<std::size_t> torches_out_;  ///< The torches whose flames flame_buffer_ leaves out.
    GlProgram depth_program_;               ///< Draws only depth, for the pre-pass of draw().
    GlProgram shadow_program_;
    GlTexture shadow_maps_;  ///< Cube map array with the shadow map of each slot of `shadow_cache_`.
    GlFramebuffer shadow_framebuffer_;
    /// Depth texture array of two layers, as large as a face of a shadow map: the distances to the nearest front faces
    /// and back faces of one face, whose midpoints the resolve program writes into `shadow_maps_`.
    GlTexture shadow_scratch_;
    GlFramebuffer shadow_scratch_framebuffer_;   ///< Draws into one layer of `shadow_scratch_` at a time.
    GlProgram shadow_resolve_program_;           ///< Writes the midpoints of `shadow_scratch_` as the depth.
    GlVertexArray shadow_resolve_vertex_array_;  ///< Empty: the resolve program needs no vertex attributes.
    /// Whether the shadow maps in the slots hold midpoints, see ShadowSettings::midpoint.
    bool shadow_midpoint_ = true;
    ShadowCache shadow_cache_;
    /// The range of the light whose shadow map is in each slot, when the map was drawn. Zero for no map, or for a
    /// map that must be drawn again because a door moved.
    std::vector<float> shadow_ranges_;
    /// The position of the light whose shadow map is in each slot, when the map was drawn.
    std::vector<glm::vec3> shadow_positions_;
    std::optional<glm::vec3> exit_center_;  ///< Center of the exit's cube, or none if the level has no exit.
    GlProgram exit_program_;
    GlVertexArray exit_vertex_array_;
    GlBuffer exit_buffer_;  ///< The cube of build_exit_mesh().
    GLsizei exit_vertex_count_ = 0;
    std::vector<Door> doors_;           ///< The doors of the world.
    std::vector<float> door_openness_;  ///< How far each door was open when the door buffer was filled.
    GlVertexArray door_vertex_array_;
    GlBuffer door_buffer_;  ///< The halves of all doors, see build_door_mesh().
    GlTexture door_texture_;
    GlProgram marker_program_;
    GlVertexArray marker_vertex_array_;
    GlBuffer marker_buffer_;  ///< The marker's triangles, filled on every draw that has a marker.
    GlProgram sprite_program_;
    GlVertexArray sprite_vertex_array_;
    GlBuffer sprite_buffer_;  ///< One SpriteInstance per bag or monster, filled on every draw that has them.
    std::vector<GlTexture> bag_textures_;  ///< The picture of each size of bags, an array texture of one layer.
    std::vector<float> bag_aspects_;       ///< Width of each picture of bag_textures_ divided by its height.
    /// The pictures of each type of monsters, in the order of MonsterType.
    std::vector<MonsterTexture> monster_textures_;
    GlProgram water_program_;
    GlVertexArray water_vertex_array_;  ///< Without attributes, see kWaterVertexShader.
    WorldBounds bounds_;                ///< The bounds of the world, which the water surface covers.
    WaterUniforms water_uniforms_;      ///< The water of the current draw(), for use_with_water().
    RenderStats stats_;
};

}  // namespace manifold
