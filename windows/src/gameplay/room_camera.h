#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dokodemo::gameplay {

inline std::array<float,16> RoomCamera(float x, float z, float fov, float distance=4400.f) {
    // BOOT 7E28 / 80E4 / 8140. Source world uses Z up and the camera
    // looks toward positive Y. These are projection * view in column order.
    const float fy = 1.f / std::tan(fov * 3.14159265358979323846f / 360.f);
    const float fx = fy * 272.f / 480.f;
    const float near_z = 100.f, far_z = 10400.f;
    const float z_scale = (far_z + near_z) / (far_z - near_z);
    const float z_shift = -2.f * far_z * near_z / (far_z - near_z);
    return {fx, 0, 0, 0, 0, 0, z_scale, 1, 0, fy, 0, 0, -x * fx, -z * fy, distance * z_scale + z_shift, distance};
}

// The Windows camera looks along positive Y. Each visible vertex allows
// intervals of eye positions for the current field of view. The whole
// pose fits when both pairs overlap. Leave two pixels at each edge.
struct WalkerBounds {
    explicit WalkerBounds(float fov)
        : slope(std::tan(fov * radians) * padding) {}
    static constexpr float radians = 3.14159265358979323846f / 360.f;
    static constexpr float padding = 134.f / 136.f;
    const float slope;
    static constexpr float aspect = 238.f / 134.f;
    float low = 0, high = 0, left = 0, right = 0, nearest = 0;
    // On Windows a full four-line panel sits to the right of a single
    // speaker. Keep the 72-pixel text half, its six-pixel frame and a
    // three-pixel gap clear. Only the tail tracks gestures horizontally.
    static constexpr float panel_half = 72.f;
    static constexpr float panel_center = 370.f;
    static constexpr float panel_clearance = panel_center - 240.f - (panel_half + 6.f + 3.f);
    float for_message = 0;

    // Start the vertical pan before the extreme pose is reached. A
    // disjoint prediction may require a little more width, but can
    // never discard the constraints from the actual current pose.
    void Anticipate(const WalkerBounds& ahead, float eye, unsigned wait) {
        if (!ahead.nearest || !wait) return;
        low = std::max(low, eye + (ahead.low - eye) / wait);
        high = std::min(high, eye + (ahead.high - eye) / wait);
    }

    void Include(float x, float y, float z) {
        const float depth = 4400.f + y;
        if (depth < 100.f) return;
        const float half = depth * slope;
        low = nearest ? std::max(low, z - half) : z - half;
        high = nearest ? std::min(high, z + half) : z + half;
        const float anchor = x - half * (panel_clearance / 134.f);
        for_message = nearest ? std::max(for_message, anchor) : anchor;
        const float reach = half * aspect;
        left = nearest ? std::max(left, x - reach) : x - reach;
        right = nearest ? std::min(right, x + reach) : x + reach;
        nearest = nearest ? std::min(nearest, depth) : depth;
    }
};

struct RoomCameraState {
    float x = 0, z = 980, fov = 30;
    float from_x = 0, from_z = 0, from_fov = 0, target_fov = 0, ratio = 0;
    enum class Mode { wide, approaching, close, retreating, following };
    Mode mode = Mode::wide;
    float wide_target_x = 0;
    bool paired = false;
    // CT2871/2925/2585/246B/2501 is independent of GAME44's dialogue view.
    bool follow = false, first_sample = false;
    unsigned room_motion = 0;

    float framing = 0, lateral = 0;
    // The pair starts on the last rendered solo frame. Fade that frame's
    // extra panel clearance without feeding it into the tracking filter.
    float pair_pan = 0.f, pair_lift = 0.f, pair_weight = 0.f;
    float ViewX() const { return x + framing + lateral + speaker_x + pair_weight * pair_pan; }

    // Keep unadjusted GAME44 values for the script. Adapt only walking
    // views, and blend back in as a conversation returns to the wide shot.
    float lift = 0, wider = 0, walk_weight = 1.f;
    float ViewZ() const { return z + lift + speaker_z + pair_weight * pair_lift; }
    float ViewFov() const { return fov + wider; }

    // A one-person conversation needs room for the four-line panel.
    // These are Windows view offsets. Keep them out of the tracking
    // filter, the GAME44 targets and the second speaker's framing.
    float speaker_x = 0.f, speaker_z = 0.f;
    float reserve = 0.f, shot_lift = 0.f, shot_weight = 0.f;
    bool SingleShot() const {
        return !paired && (mode == Mode::approaching || mode == Mode::close || mode == Mode::retreating);
    }
    void ReleaseSpeaker() {
        speaker_x = speaker_z = shot_lift = reserve = 0.f;
    }
    void FitSpeaker(const WalkerBounds& bounds, const std::array<float,2>& subject, float right) {
        if (!bounds.nearest) return;
        const float center = mode == Mode::approaching ? subject[0] : x;
        const float needed = std::max(bounds.for_message - center, 0.f);
        // Keep space for a moving hand until this shot ends. Ease out
        // with the same sample as the camera, before the next ratio.
        const float per_pixel = (4400.f + subject[1]) * bounds.slope / 134.f;
        if (mode == Mode::approaching && shot_weight == 0.f && needed > 0.f) {
            // If the opening pose would cover the text, frame the actor
            // in the space beside it from the start of the zoom. Leave
            // the original composition alone when the pose already fits.
            reserve = WalkerBounds::panel_half * per_pixel;
        }
        if (mode != Mode::retreating) reserve = std::max(reserve, needed);
        const float weight = mode == Mode::close ? 1.f : shot_weight;
        const float limit = std::max(0.f, right - (center + framing + lateral));
        const float offset = weight * std::min(limit, reserve);
        // A new clip can start just as the first line opens. Ease a
        // growing offset by up to six pixels per zoom tick at the target
        // depth. The settled shot always respects the full silhouette.
        speaker_x = mode == Mode::approaching ? std::min(offset, speaker_x + 6.f * per_pixel) : offset;
        if (mode == Mode::retreating) {
            speaker_z = weight * shot_lift;
        } else {
            const float aim = mode == Mode::approaching ? 600.f : z;
            const float top = bounds.low - aim, bottom = bounds.high - aim;
            const float prior = std::abs(shot_lift) < .05f ? 0.f : .94f * shot_lift;
            if (top <= bottom) shot_lift = std::clamp(prior, top, bottom);
            speaker_z = weight * shot_lift;
        }
    }
    void FitWalker(const WalkerBounds& bounds) {
        if (!bounds.nearest || !walk_weight) {
            lateral = lift = wider = 0;
            return;
        }
        // Keep the existing lens when a vertical pan is enough. If the
        // intervals are disjoint, the nearest vertex gives a conservative
        // envelope for the smallest extra angle. Release gradually so
        // alternating feet do not make the camera rock on every step.
        const float gap = std::max(0.f, (bounds.low - bounds.high) * .5f);
        const float center = (bounds.low + bounds.high) * .5f;
        const float previous = std::abs(lift) < .05f ? z : z + .94f * lift;
        const float eye = gap ? center : std::clamp(previous, bounds.low, bounds.high);
        lift = walk_weight * (eye - z);
        // The root margin covers most poses. A foot or a hand can
        // travel past it mid-stride. Use the actual horizontal reach
        // before blending back to the original tracking position.
        const float center_x = x + framing;
        const float prior_x = std::abs(lateral) < .05f ? center_x : center_x + .94f * lateral;
        const float side_gap = std::max(0.f, (bounds.left - bounds.right) * .5f);
        const float eye_x = side_gap ? (bounds.left + bounds.right) * .5f
                                     : std::clamp(prior_x, bounds.left, bounds.right);
        lateral = walk_weight * (eye_x - center_x);
        const auto extra = std::max(gap, side_gap / WalkerBounds::aspect) / bounds.nearest;
        const float needed = extra ?
            std::atan((bounds.slope + extra) / WalkerBounds::padding) / WalkerBounds::radians - fov : 0.f;
        wider = walk_weight * std::max(needed, wider < .001f ? 0.f : .94f * wider);
    }

    void FrameWalker(const std::array<float,2>& point) {
        framing = 0.f;
        if (mode == Mode::approaching || mode == Mode::close) {
            lateral = lift = wider = walk_weight = 0.f;
            return;
        }
        // The Windows projection can lose a walker past the track limit.
        // Leave room for the foot closest to the camera. Its projected
        // width relative to the origin increases at the wider angle.
        // These margins are presentation choices measured at 18 and 30
        // degrees. Interpolate through the return from a conversation.
        const float margin = 480.f + 64.f * std::clamp((fov - 18.f) / 12.f, 0.f, 1.f);
        const float half_width = (4400.f + point[1]) * std::tan(fov * 3.14159265359f / 360.f) * (240.f / 136.f);
        const float travel = std::max(0.f, half_width - margin);
        framing = std::clamp(x, point[0] - travel, point[0] + travel) - x;
    }

    void SetFollow(bool active) {
        if (active == follow) return; // NEKO 206D, ROBO 206E, others 2083.
        follow = active;
        ReleaseSpeaker();
        framing = lateral = lift = wider = 0.f;
        pair_weight = 0.f;
        walk_weight = 1.f;
        // GAME80 at 1D328 calls 8794 or 87C0. Both restart tracking at
        // full weight (8110). The actor target is 600 high (94DC).
        first_sample = true;
        paired = false;
        mode = active ? Mode::following : Mode::wide;
        fov = active ? 18.f : 30.f;
        z = active ? 600.f : 980.f;
    }

    // The entrance hall has its own rail (DATA+D38). 82A8 chooses
    // the rail from the actor's position. Its near end also serves
    // as the stopping point for a wide shot (7D68..7D90).
    bool hall_stop = false;
    static float HorizontalTarget(float position, bool away, bool hall, float padding) {
        if (away) return std::clamp(position,-2500.f-padding,2500.f+padding);
        if (hall) return std::clamp(position,3700.f-padding,4500.f+padding);
        return std::clamp(position,-950.f-padding,950.f+padding);
    }

    // 79D8 and 7B1C select a depth interval using 53E0C (floor).
    // Only the interval lookup uses tenths. Interpolate the original depth.
    template<std::size_t N>
    static float Lens(float y, const float (&depths)[N], const float (&angles)[N]) {
        if (y <= depths[0]) return angles[0];
        if (y >= depths[N-1]) return angles[N-1];
        const float key = std::floor(10.f * y) * .1f;
        for (std::size_t i = 1; i < N; ++i) {
            if (key >= depths[i-1] && key < depths[i]) {
                const auto t = std::clamp((y - depths[i-1]) / (depths[i] - depths[i-1]), 0.f, 1.f);
                return (1.f - t) * angles[i-1] + t * angles[i];
            }
        }
        return 30.f;
    }

    static float FovForY(float y, bool pair) {
        if (pair) {
            constexpr float depths[]{0, 1200}, fields[]{28, 22}; // DATA+D20
            return Lens(y, depths, fields);
        }
        // DATA+CFC points all five companions to the same four keys.
        constexpr float depths[]{-1000, 0, 2000, 3000}, fields[]{23, 18, 13, 11};
        return Lens(y, depths, fields);
    }

    void Move(const std::array<float, 2> &point, bool request, bool return_wide,
              bool pair_request, bool away) {
        const bool hall = !away && point[0] > 2500.f;
        const bool snap = first_sample;
        first_sample = false;
        if (return_wide && (mode == Mode::approaching || mode == Mode::close)) {
            // 2989 calls 206D(0,false). Clear only the script toggle so
            // GAME44(0) can finish its normal animated return.
            follow = false;
            // 234F8 -> 7844 records the current pose and samples the
            // wide horizontal clamp once before reversing the interpolation.
            from_fov = fov;
            from_x = x;
            from_z = z;
            // 78B8 uses the same scene limits as the moving wide view.
            wide_target_x = HorizontalTarget(x, away, hall, 0.f);
            ratio = 1.f;
            mode = Mode::retreating;
        }
        if (pair_request || (request && (mode == Mode::wide || mode == Mode::following))) {
            // GAME44(1) -> 2352C -> 7844 captures the existing wide camera.
            if (pair_request) {
                pair_pan = speaker_x + pair_weight * pair_pan;
                pair_lift = speaker_z + pair_weight * pair_lift;
                from_x = x + framing + lateral;
                from_z = z + lift;
            } else {
                from_x = ViewX();
                from_z = ViewZ();
            }
            from_fov = ViewFov();
            paired=pair_request;
            // GAME44(2) -> 23544 sets +B3 and restarts the interpolation.
            // 7B1C reads two depth keys at DATA+D20 for a shared view.
            target_fov = FovForY(point[1],paired);
            ratio = 0;
            mode = Mode::approaching;
        }
        // The five companions have the same -400 entry at D30E4. Both
        // 8034 (zoom) and 809C (tracking) read it via 82F4 for GAME44(2).
        walk_weight = 1.f;
        pair_weight = 0.f;
        const float subject_x = paired ? point[0] - 400.f : point[0];
        if (mode == Mode::following) {
            // 86B4..8740 uses abs, sqrt and floor to expand the bounds
            // by the difference in half-angle roots, in tenths of a unit.
            constexpr float pi = 3.14159265358979323846f;
            const float padding = .1f*std::floor(10.f*(4400.f*std::sqrt(pi/12.f) -
                                                        4400.f*std::sqrt(fov*pi/180.f*.5f)));
            const float target = HorizontalTarget(point[0],away,hall,padding);
            x = std::floor(snap ? target : .95f*x + .05f*target); // 8578..8624
        } else if (mode == Mode::wide) {
            // Once the previous camera position reaches the door, stay
            // there until a wide frame selects a different rail. The
            // follow camera uses the expanded interval without this stop.
            hall_stop = hall && (hall_stop || x >= 3700.f);
            const float target = HorizontalTarget(point[0], away, hall, 0.f);
            x = hall_stop ? 3700.f : std::floor(snap ? target : .95f*x + .05f*target);
        } else if (mode == Mode::approaching) {
            // 7FCC samples 4308 with zero endpoint tangents, then advances
            // by 1/(D98D0 * (60 / source tick scalar 2)).
            const float s = ratio * ratio * (3.f - 2.f * ratio);
            shot_weight = s;
            if (paired) pair_weight = 1.f - s;
            fov = (1.f - s) * from_fov + s * target_fov;
            x = (1.f - s) * from_x + s * subject_x;
            z = (1.f - s) * from_z + s * 600.f;
            ratio += 1.f / ((2.f / 3.f) * 30.f);
            if (ratio > 1.f) {
                ratio = 1.f;
                if (fov <= target_fov)
                    mode = Mode::close;
            }
        } else if (mode == Mode::retreating) {
            const float s = ratio * ratio * (3.f - 2.f * ratio);
            shot_weight = s;
            walk_weight = 1.f - s;
            fov = (1.f - s) * 30.f + s * from_fov;
            x = (1.f - s) * wide_target_x + s * from_x;
            z = (1.f - s) * 980.f + s * from_z;
            ratio -= 1.f / (.833333373f * 30.f);
            if (ratio < 0.f) {
                ratio = 0;
                if (fov >= 30.f)
                    mode = Mode::wide;
            }
        } else {
            // 808C -> 53E0C floors both held views. Rounding to nearest
            // can leave the pair ten units off centre indefinitely.
            x = std::floor(.95f * x + .05f * subject_x);
        }
        if (mode == Mode::wide) walk_weight = 1.f;
        if (!SingleShot()) ReleaseSpeaker();
        FrameWalker(point);
    }
};

} // namespace dokodemo::gameplay
