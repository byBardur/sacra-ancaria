#pragma once
#include "ddraw9/skin.h"

#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

// The game's own bodies and movements, read for [Render] Crowd (crowd.h) from the models.pak the game plays with: Granny files in one
// container (motore's grn_lettore.py, after OpenSacred). Read only, on a thread of its own, with nothing of the game's code: whatever is not
// as expected there leaves somebody out, no more.
namespace CrowdModels
{
    struct Piece
    {
        uint32_t first = 0, count = 0;      // indices
        std::string picture;                // the texture's name in the file, capitals
    };

    struct Body
    {
        std::vector<DDraw9::Skin::Vertex> vertices;
        std::vector<uint16_t> order;
        std::vector<Piece> pieces;          // one a picture
        std::vector<uint8_t> bones;         // of its palette, each the number of a bone of the skeleton
        std::vector<float> pivots;          // ... and where that rests: 3 floats a bone
        // Bones a clip follows besides, whether the body hangs on them or not: its feet with their tips, left and right, and its head.
        static constexpr size_t kMarks = 5;
        static constexpr uint8_t kNoBone = 0xFF;
        uint8_t marks[kMarks] = {kNoBone, kNoBone, kNoBone, kNoBone, kNoBone};
        size_t columns() const { return bones.size() + kMarks; }
    };

    // A bone at a moment: how it turned from where it rests, and where it is.
    struct Pose
    {
        int16_t turn[4];                    // a quaternion, x y z w
        int16_t place[3];                   // times the clip's `unit`
    };

    struct Clip
    {
        float seconds = 0.0f, unit = 0.0f;
        uint32_t frames = 0;
        std::vector<Pose> poses;            // frames x the body's columns: its bones in their order, then its marks
    };

    // Triangles that hang on a bone, as the body rests: what somebody holds.
    struct Extra
    {
        struct Corner
        {
            float position[3], normal[3], uv[2];
        };
        std::string picture, bone;
        std::vector<Corner> corners;
    };

    class Skeleton;

    class Pack
    {
    public:
        explicit Pack(const std::string& path);
        ~Pack();
        Pack(const Pack&) = delete;
        Pack& operator=(const Pack&) = delete;
        bool good() const { return m_models > 0; }

        bool body(const std::string& model, const std::vector<const Extra*>& extras, Body& out);
        // The movement in that slot of the model's, `rate` moments a second.
        bool clip(const std::string& model, uint32_t slot, float rate, const Body& of, Clip& out);
        // A thing of the game's own, its triangles turned and moved by `place` (three rows of four) to where a hand holds it.
        bool thing(const std::string& model, const float* place, Extra& out);
        // Where a bone of that name stands in the model's skeleton; less than 0: it has none.
        int bone(const std::string& model, const std::string& name);

    private:
        struct Record
        {
            uint32_t at = 0;                // of its descriptor
        };
        bool file(uint32_t record, std::vector<uint8_t>& out);
        const Skeleton* skeleton(const std::string& model);

        std::FILE* m_file = nullptr;
        uint32_t m_models = 0;
        std::vector<Record> m_records;
        std::map<std::string, uint32_t> m_names;
        std::map<std::string, std::unique_ptr<Skeleton>> m_skeletons;
    };
}
