// The game's bodies and movements for the crowd (crowd_models.h). The container: "MDL" 3, a header of 0x100 bytes (+4 how many entries, +8
// how many of them are models, the first ones), then 12 bytes an entry (its kind, where, how long); there a descriptor: +0 the name, +0x24
// where the Granny file begins and how long it is, for a model +0x70 its 256 slots of movements, each counted from the last model on.
// A Granny file: a signature of 64 bytes, a table of sections, in the one of objects a tree of nodes in the order they are entered.
#include "pch.h"
#include "render/crowd_models.h"
#include "log.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace
{
    using namespace CrowdModels;

    enum : uint32_t
    {
        kFile = 0xCA5E0000, kObjectsSection = 0xCA5E0103,
        kStrings = 0xCA5E0200, kObjects = 0xCA5E0F03, kObject = 0xCA5E0F00, kProperties = 0xCA5E0F05, kProperty = 0xCA5E0F01,
        kValues = 0xCA5E0F06, kValue = 0xCA5E0F02, kReference = 0xCA5E0F04,
        kSkeletons = 0xCA5E0507, kSkeleton = 0xCA5E0505, kBones = 0xCA5E0508, kBone = 0xCA5E0506,
        kMeshes = 0xCA5E0602, kMesh = 0xCA5E0601, kVertexSets = 0xCA5E0604, kVertexSet = 0xCA5E0603, kPositions = 0xCA5E0801, kNormals = 0xCA5E0802,
        kUvSets = 0xCA5E0804, kUvSet = 0xCA5E0803, kWeights = 0xCA5E0702, kTriangles = 0xCA5E0901,
        kForms = 0xCA5E0C01, kForm = 0xCA5E0C00, kFormMeshes = 0xCA5E0C06, kFormMesh = 0xCA5E0C03, kMeshBones = 0xCA5E0C09, kMeshBone = 0xCA5E0C0A,
        kFormSkeletons = 0xCA5E0C07, kFormSkeleton = 0xCA5E0C08, kFormChannels = 0xCA5E0C02, kChannels = 0xCA5E0B01, kChannel = 0xCA5E0B00,
        kTextures = 0xCA5E0304, kTexture = 0xCA5E0301, kMaterials = 0xCA5E0D01, kMaterial = 0xCA5E0D00, kMaterialTexture = 0xCA5E0D03,
        kModels = 0xCA5E0E01, kModel = 0xCA5E0E00, kPasses = 0xCA5E0E07, kPass = 0xCA5E0E02, kPassTriangles = 0xCA5E0E06,
        kAnimations = 0xCA5E1205, kAnimation = 0xCA5E1200, kTracks = 0xCA5E1203, kTrack = 0xCA5E1204,
    };

    std::string capitals(std::string s)
    {
        for (char& c : s)
        {
            c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
        }
        return s;
    }

    // The tree of a file's objects. Every read is inside it, or it is broken.
    class Tree
    {
    public:
        explicit Tree(std::vector<uint8_t> bytes) : m_bytes(std::move(bytes))
        {
            uint32_t head[5];
            if (m_bytes.size() < 0x60)
            {
                return;
            }
            std::memcpy(head, m_bytes.data() + 0x40, sizeof(head));
            if (head[0] != kFile || head[1] > 64 || 0x60 + 20ull * head[1] > m_bytes.size())
            {
                return;
            }
            for (uint32_t i = 0; i < head[1]; ++i)
            {
                uint32_t entry[5], next[5] = {0, 0, static_cast<uint32_t>(m_bytes.size())};
                std::memcpy(entry, m_bytes.data() + 0x60 + 20 * i, sizeof(entry));
                if (i + 1 < head[1])
                {
                    std::memcpy(next, m_bytes.data() + 0x60 + 20 * (i + 1), sizeof(next));
                }
                if (entry[0] == kObjectsSection)
                {
                    read(entry[2], next[2]);
                    return;
                }
            }
        }

        bool good() const { return !m_nodes.empty() && !m_broken; }
        size_t nodes() const { return m_nodes.size(); }
        uint32_t tag(int node) const { return m_nodes[node].tag; }

        template <class F>
        void each(int of, F&& f) const                  // of: -1 the root
        {
            const int end = of < 0 ? static_cast<int>(m_nodes.size()) : std::min<int>(of + 1 + static_cast<int>(m_nodes[of].below), static_cast<int>(m_nodes.size()));
            for (int i = of + 1; i < end; i += 1 + static_cast<int>(m_nodes[i].below))
            {
                f(i);
            }
        }
        int child(int of, uint32_t tag) const           // the first with that tag; kNone: none (and so for what is asked of kNone)
        {
            int found = kNone;
            if (of != kNone)
            {
                each(of, [&](int i) { found = found == kNone && m_nodes[i].tag == tag ? i : found; });
            }
            return found;
        }
        int under(std::initializer_list<uint32_t> path) const
        {
            int at = -1;
            for (const uint32_t tag : path)
            {
                at = child(at, tag);
            }
            return at;
        }
        std::vector<int> all(int of, uint32_t tag) const
        {
            std::vector<int> out;
            if (of != kNone)
            {
                each(of, [&](int i) { if (m_nodes[i].tag == tag) { out.push_back(i); } });
            }
            return out;
        }

        size_t size(int node) const { return node == kNone ? 0 : m_nodes[node].end - m_nodes[node].begin; }
        const uint8_t* data(int node) const { return m_bytes.data() + (node == kNone ? 0 : m_nodes[node].begin); }
        template <class T>
        T at(int node, size_t offset) const
        {
            T v{};
            if (offset + sizeof(T) > size(node))
            {
                m_broken = true;
                return v;
            }
            std::memcpy(&v, data(node) + offset, sizeof(T));
            return v;
        }
        template <class T>
        std::vector<T> array(int node, size_t offset = 0, size_t count = ~size_t{0}) const
        {
            const size_t there = size(node) > offset ? (size(node) - offset) / sizeof(T) : 0;
            if (count != ~size_t{0} && count > there)
            {
                m_broken = true;
                return {};
            }
            std::vector<T> out(std::min(count, there));
            if (!out.empty())
            {
                std::memcpy(out.data(), data(node) + offset, out.size() * sizeof(T));
            }
            return out;
        }

        // The name of what a node points at.
        std::string named(int node) const
        {
            const int r = child(node, kReference);
            const uint32_t n = r == kNone ? 0 : at<uint32_t>(r, 0);
            return n >= 1 && n <= m_names.size() ? m_names[n - 1] : std::string();
        }

        static constexpr int kNone = -2;

    private:
        struct Node
        {
            uint32_t tag, begin, end, below;
        };

        void read(uint32_t begin, uint32_t end)
        {
            uint32_t count = 0;
            if (begin + 16ull > end || end > m_bytes.size())
            {
                return;
            }
            std::memcpy(&count, m_bytes.data() + begin, 4);
            if (count < 2 || begin + 16 + 12ull * count > end)
            {
                return;
            }
            std::vector<std::array<uint32_t, 3>> raw(count);
            std::memcpy(raw.data(), m_bytes.data() + begin + 16, 12ull * count);
            m_nodes.resize(count - 1);                  // the last one only ends the one before
            for (uint32_t i = 0; i + 1 < count; ++i)
            {
                if (raw[i][1] > raw[i + 1][1] || raw[i + 1][1] > end - begin || raw[i][2] > count)
                {
                    m_nodes.clear();
                    return;
                }
                m_nodes[i] = {raw[i][0], begin + raw[i][1], begin + raw[i + 1][1], raw[i][2]};
            }
            names();
        }

        void names()
        {
            const int table = child(-1, kStrings);
            std::vector<std::string> strings;
            if (size(table) > 8)
            {
                const char* p = reinterpret_cast<const char*>(data(table)) + 8;
                const char* const end = reinterpret_cast<const char*>(data(table)) + size(table);
                for (const uint32_t count = at<uint32_t>(table, 0); p < end && strings.size() < count;)
                {
                    const size_t n = strnlen(p, static_cast<size_t>(end - p));
                    strings.emplace_back(p, n);
                    p += n + 1;
                }
            }
            for (const int o : all(child(-1, kObjects), kObject))
            {
                std::string name;
                for (const int p : all(child(o, kProperties), kProperty))
                {
                    const std::vector<int> values = all(child(p, kValues), kValue);
                    const uint32_t key = at<uint32_t>(p, 0);
                    if (key < strings.size() && strings[key] == "__ObjectName" && values.size() == 1)
                    {
                        const uint32_t which = at<uint32_t>(values[0], 4);
                        name = which < strings.size() ? strings[which] : name;
                    }
                }
                m_names.push_back(std::move(name));
            }
        }

        std::vector<uint8_t> m_bytes;
        std::vector<Node> m_nodes;
        std::vector<std::string> m_names;
        mutable bool m_broken = false;
    };

    // Rows of a matrix that turns, and a move: out = turn v + move.
    struct Place
    {
        double turn[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        double move[3] = {};
    };

    Place operator*(const Place& a, const Place& b)
    {
        Place out;
        for (int i = 0; i < 3; ++i)
        {
            out.move[i] = a.move[i];
            for (int j = 0; j < 3; ++j)
            {
                out.turn[i][j] = a.turn[i][0] * b.turn[0][j] + a.turn[i][1] * b.turn[1][j] + a.turn[i][2] * b.turn[2][j];
                out.move[i] += a.turn[i][j] * b.move[j];
            }
        }
        return out;
    }

    Place placed(const double* t, const double* q, const double* scale)     // a rotation, on its right a matrix that shears and scales
    {
        const double x = q[0], y = q[1], z = q[2], w = q[3];
        Place r, s;
        const double turn[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)}, {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
            {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
        std::memcpy(r.turn, turn, sizeof(turn));
        std::memcpy(s.turn, scale, sizeof(s.turn));
        Place out = r * s;
        std::copy_n(t, 3, out.move);
        return out;
    }

    // The turn of `now` against `rest`: now's matrix times the inverse of rest's.
    void against(const Place& now, const Place& rest, double (&out)[3][3])
    {
        const auto& m = rest.turn;
        const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
            m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
        const double by = std::abs(det) > 1e-12 ? 1.0 / det : 0.0;
        double inverse[3][3];
        for (int i = 0; i < 3; ++i)
        {
            for (int j = 0; j < 3; ++j)
            {
                const int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, d = (i + 2) % 3;
                inverse[i][j] = (m[a][c] * m[b][d] - m[a][d] * m[b][c]) * by;
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            for (int j = 0; j < 3; ++j)
            {
                out[i][j] = now.turn[i][0] * inverse[0][j] + now.turn[i][1] * inverse[1][j] + now.turn[i][2] * inverse[2][j];
            }
        }
    }

    std::array<double, 4> quaternion(const double (&m)[3][3])
    {
        std::array<double, 4> q;
        const double trace = m[0][0] + m[1][1] + m[2][2];
        if (trace > 0)
        {
            const double s = std::sqrt(trace + 1.0) * 2;
            q = {(m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, 0.25 * s};
        }
        else
        {
            const int i = m[1][1] > m[0][0] ? (m[2][2] > m[1][1] ? 2 : 1) : (m[2][2] > m[0][0] ? 2 : 0), j = (i + 1) % 3, k = (i + 2) % 3;
            const double s = std::sqrt(std::max(1.0 + m[i][i] - m[j][j] - m[k][k], 1e-12)) * 2;
            q[i] = 0.25 * s;
            q[j] = (m[j][i] + m[i][j]) / s;
            q[k] = (m[k][i] + m[i][k]) / s;
            q[3] = (m[k][j] - m[j][k]) / s;
        }
        const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        for (double& x : q)
        {
            x /= n;
        }
        return q;
    }

    // A curve of a movement: its keys, `size` numbers each. Kind 2 is a quadratic B-spline whose keys are its control points.
    struct Curve
    {
        uint32_t kind = 0;
        size_t size = 0;
        std::vector<float> times, keys;

        void at(double t, bool turns, double* out) const
        {
            const int n = static_cast<int>(times.size());
            const auto key = [&](int i) { return keys.data() + static_cast<size_t>(i) * size; };
            if (n == 1 || kind == 0)
            {
                const int j = std::max(0, static_cast<int>(std::upper_bound(times.begin(), times.end(), t, [](double a, float b) { return a < b; }) - times.begin()) - 1);
                std::copy_n(key(j), size, out);
            }
            else
            {
                const int found = static_cast<int>(std::lower_bound(times.begin(), times.end(), t, [](float a, double b) { return a < b; }) - times.begin());
                const int j = std::min(std::max(found - 1, 0), n - 2);
                double by[3] = {};
                const float* const c = key(j + 1);
                const float* const b = key(j);
                const float* const a = key(std::max(j - 1, 0));
                if (kind == 1)
                {
                    const double f = std::clamp((t - times[j]) / (static_cast<double>(times[j + 1]) - times[j]), 0.0, 1.0);
                    by[1] = 1 - f;
                    by[2] = f;
                }
                else
                {
                    const double tb = times[j], tc = times[j + 1], td = times[std::min(j + 2, n - 1)], ta = j == 0 ? tb - 1.0 : times[j - 1];
                    const double f1 = (t - tb) / (tc - tb), f2 = (t - ta) / (tc - ta), g = f1 + f2 - f1 * f2, h = f1 * (t - tb) / (td - tb);
                    by[0] = 1 - g;
                    by[1] = g - h;
                    by[2] = h;
                }
                if (turns)
                {
                    const auto towards = [&](const float* p) { double d = 0; for (int i = 0; i < 4; ++i) { d += static_cast<double>(p[i]) * c[i]; } return d < 0 ? -1.0 : 1.0; };
                    by[0] *= towards(a);
                    by[1] *= towards(b);
                }
                for (size_t i = 0; i < size; ++i)
                {
                    out[i] = a[i] * by[0] + b[i] * by[1] + c[i] * by[2];
                }
            }
            if (turns)
            {
                const double length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
                for (int i = 0; i < 4 && length > 0; ++i)
                {
                    out[i] /= length;
                }
            }
        }
    };
}

class CrowdModels::Skeleton
{
public:
    struct Bone
    {
        uint32_t parent = 0;
        Place own, rest;
        std::string name;
    };
    std::vector<Bone> bones;

    explicit Skeleton(const Tree& tree)
    {
        for (const int b : tree.all(tree.under({kSkeletons, kSkeleton, kBones}), kBone))
        {
            Bone bone;
            bone.parent = tree.at<uint32_t>(b, 0);
            double v[16];
            for (int i = 0; i < 16; ++i)
            {
                v[i] = tree.at<float>(b, 4 + 4 * static_cast<size_t>(i));
            }
            bone.own = placed(v, v + 3, v + 7);
            if (bone.parent > bones.size() || (bone.parent == bones.size() && !bones.empty()))
            {
                bones.clear();
                return;
            }
            bone.rest = bones.empty() ? bone.own : bones[bone.parent].rest * bone.own;
            bones.push_back(std::move(bone));
        }
        // Their names: the form's channel of each.
        std::vector<std::string> channels;
        for (const int c : tree.all(tree.child(-1, kChannels), kChannel))
        {
            channels.push_back(tree.named(c));
        }
        const std::vector<uint32_t> of = tree.array<uint32_t>(tree.under({kForms, kForm, kFormSkeletons, kFormSkeleton, kFormChannels}));
        for (size_t i = 0; i < bones.size() && i < of.size(); ++i)
        {
            bones[i].name = of[i] >= 1 && of[i] <= channels.size() ? channels[of[i] - 1] : std::string();
        }
    }
};

CrowdModels::Pack::Pack(const std::string& path)
{
    if (fopen_s(&m_file, path.c_str(), "rb") || !m_file)
    {
        m_file = nullptr;
        return;
    }
    uint32_t head[64];
    if (std::fread(head, 1, sizeof(head), m_file) != sizeof(head) || head[0] != 0x034C444Du || head[1] > 100000 || head[2] > head[1])
    {
        return;
    }
    std::vector<std::array<uint32_t, 3>> entries(head[1]);
    if (std::fread(entries.data(), 12, entries.size(), m_file) != entries.size())
    {
        return;
    }
    m_records.resize(entries.size());
    for (size_t i = 0; i < entries.size(); ++i)
    {
        m_records[i].at = entries[i][1];
    }
    for (uint32_t i = 0; i < head[2]; ++i)
    {
        char name[33] = {};
        if (_fseeki64(m_file, m_records[i].at, SEEK_SET) || std::fread(name, 1, 32, m_file) != 32)
        {
            return;
        }
        m_names.emplace(capitals(name), i);
    }
    m_models = head[2];
}

CrowdModels::Pack::~Pack()
{
    if (m_file)
    {
        std::fclose(m_file);
    }
}

bool CrowdModels::Pack::file(uint32_t record, std::vector<uint8_t>& out)
{
    uint32_t where[2];
    if (record >= m_records.size() || _fseeki64(m_file, m_records[record].at + 0x24ll, SEEK_SET) || std::fread(where, 1, 8, m_file) != 8 || where[1] > (32u << 20) ||
        _fseeki64(m_file, where[0], SEEK_SET))
    {
        return false;
    }
    out.resize(where[1]);
    return std::fread(out.data(), 1, out.size(), m_file) == out.size();
}

const CrowdModels::Skeleton* CrowdModels::Pack::skeleton(const std::string& model)
{
    std::unique_ptr<Skeleton>& s = m_skeletons[model];
    const auto found = m_names.find(model + ".GRN");
    std::vector<uint8_t> bytes;
    if (!s && found != m_names.end() && file(found->second, bytes))
    {
        const Tree tree(std::move(bytes));
        s = tree.good() ? std::make_unique<Skeleton>(tree) : nullptr;
    }
    return s && !s->bones.empty() ? s.get() : nullptr;
}

int CrowdModels::Pack::bone(const std::string& model, const std::string& name)
{
    const Skeleton* const s = skeleton(model);
    for (size_t i = 0; s && i < s->bones.size(); ++i)
    {
        if (s->bones[i].name == name)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

namespace
{
    // The corners of a model's triangles, piece by piece of its pictures: where and how they rest, and on which bones they hang.
    struct Corner
    {
        Extra::Corner v;
        std::vector<std::pair<uint32_t, float>> bones;      // of the skeleton, the heaviest first
    };
    struct Part
    {
        std::string picture;
        std::vector<Corner> corners;
    };

    bool parts(const Tree& tree, std::vector<Part>& out)
    {
        struct Mesh
        {
            std::vector<float> positions, normals, uvs;
            std::vector<uint32_t> triangles, bones;
            std::vector<std::vector<std::pair<uint32_t, float>>> weights;
        };
        std::vector<Mesh> meshes;
        for (const int m : tree.all(tree.child(-1, kMeshes), kMesh))
        {
            Mesh& mesh = meshes.emplace_back();
            const int set = tree.child(tree.child(m, kVertexSets), kVertexSet);
            mesh.positions = tree.array<float>(tree.child(set, kPositions));
            mesh.normals = tree.array<float>(tree.child(set, kNormals));
            mesh.uvs = tree.array<float>(tree.child(tree.child(set, kUvSets), kUvSet), 4);
            mesh.triangles = tree.array<uint32_t>(tree.child(m, kTriangles));
            const int w = tree.child(m, kWeights);
            const uint32_t count = w == Tree::kNone ? 0 : tree.at<uint32_t>(w, 0);
            size_t at = 12;
            for (uint32_t i = 0; i < count && tree.good(); ++i)
            {
                const uint32_t n = tree.at<uint32_t>(w, at);
                at += 4;
                auto& one = mesh.weights.emplace_back();
                for (uint32_t j = 0; j < n && tree.good(); ++j, at += 8)
                {
                    one.emplace_back(tree.at<uint32_t>(w, at), tree.at<float>(w, at + 4));
                }
            }
        }
        std::vector<uint32_t> order;
        for (const int f : tree.all(tree.under({kForms, kForm, kFormMeshes}), kFormMesh))
        {
            const uint32_t which = tree.at<uint32_t>(f, 0) - 1;
            order.push_back(which);
            for (const int b : tree.all(tree.child(f, kMeshBones), kMeshBone))
            {
                if (which < meshes.size())
                {
                    meshes[which].bones.push_back(tree.at<uint32_t>(b, 0));
                }
            }
        }
        std::vector<std::string> textures, materials;
        for (const int t : tree.all(tree.child(-1, kTextures), kTexture))
        {
            textures.push_back(capitals(tree.named(t)));
        }
        for (const int m : tree.all(tree.child(-1, kMaterials), kMaterial))
        {
            const int t = tree.child(m, kMaterialTexture);
            const uint32_t which = t == Tree::kNone ? 0 : tree.at<uint32_t>(t, 4);
            materials.push_back(which >= 1 && which <= textures.size() ? textures[which - 1] : std::string());
        }
        for (const int p : tree.all(tree.under({kModels, kModel, kPasses}), kPass))
        {
            const uint32_t of = tree.at<uint32_t>(p, 0), material = tree.at<uint32_t>(p, 4) - 1;
            if (of >= order.size() || order[of] >= meshes.size() || material >= materials.size() || materials[material].empty())
            {
                continue;
            }
            const Mesh& mesh = meshes[order[of]];
            const std::string& picture = materials[material];
            auto part = std::find_if(out.begin(), out.end(), [&](const Part& q) { return q.picture == picture; });
            part = part == out.end() ? out.insert(part, Part{picture}) : part;
            const int list = tree.child(p, kPassTriangles);
            const uint32_t count = tree.at<uint32_t>(list, 0);
            const std::vector<uint32_t> rows = tree.array<uint32_t>(list, 4, 4ull * count);       // a triangle, and of its corners the texture coordinates
            if (!tree.good())
            {
                return false;
            }
            for (size_t i = 0; i + 3 < rows.size(); i += 4)
            {
                for (size_t k = 0; k < 3; ++k)
                {
                    const size_t t = rows[i] * 6ull;
                    const uint32_t uv = rows[i + 1 + k];
                    if (t + 6 > mesh.triangles.size() || mesh.triangles[t + k] * 3ull + 3 > mesh.positions.size() ||
                        mesh.triangles[t + 3 + k] * 3ull + 3 > mesh.normals.size() || uv * 3ull + 3 > mesh.uvs.size())
                    {
                        return false;
                    }
                    Corner& c = part->corners.emplace_back();
                    const uint32_t vertex = mesh.triangles[t + k];
                    std::copy_n(mesh.positions.data() + vertex * 3, 3, c.v.position);
                    std::copy_n(mesh.normals.data() + mesh.triangles[t + 3 + k] * 3, 3, c.v.normal);
                    std::copy_n(mesh.uvs.data() + uv * 3, 2, c.v.uv);
                    if (vertex < mesh.weights.size())
                    {
                        for (const auto& [b, w] : mesh.weights[vertex])
                        {
                            if (b < mesh.bones.size())
                            {
                                c.bones.emplace_back(mesh.bones[b], w);
                            }
                        }
                        std::stable_sort(c.bones.begin(), c.bones.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
                    }
                    else if (!mesh.bones.empty())
                    {
                        c.bones.emplace_back(mesh.bones[0], 1.0f);
                    }
                }
            }
        }
        return tree.good() && !out.empty();
    }
}

bool CrowdModels::Pack::thing(const std::string& model, const float* place, Extra& out)
{
    const auto found = m_names.find(model + ".GRN");
    std::vector<uint8_t> bytes;
    std::vector<Part> all;
    if (found == m_names.end() || !file(found->second, bytes) || !parts(Tree(std::move(bytes)), all))
    {
        return false;
    }
    for (const Part& p : all)
    {
        for (const Corner& c : p.corners)
        {
            Extra::Corner& v = out.corners.emplace_back(c.v);
            for (int i = 0; i < 3; ++i)
            {
                const float* const row = place + i * 4;
                v.position[i] = row[0] * c.v.position[0] + row[1] * c.v.position[1] + row[2] * c.v.position[2] + row[3];
                v.normal[i] = row[0] * c.v.normal[0] + row[1] * c.v.normal[1] + row[2] * c.v.normal[2];
            }
        }
    }
    return !out.corners.empty();
}

bool CrowdModels::Pack::body(const std::string& model, const std::vector<const Extra*>& extras, Body& out)
{
    const auto found = m_names.find(model + ".GRN");
    const Skeleton* const bones = skeleton(model);
    std::vector<uint8_t> bytes;
    std::vector<Part> all;
    if (!bones || found == m_names.end() || !file(found->second, bytes) || !parts(Tree(std::move(bytes)), all))
    {
        return false;
    }
    for (const Extra* e : extras)
    {
        const int hangs = bone(model, e->bone);
        if (hangs < 0)
        {
            return false;
        }
        Part& p = all.emplace_back(Part{e->picture});
        for (const Extra::Corner& c : e->corners)
        {
            p.corners.push_back({c, {{static_cast<uint32_t>(hangs), 1.0f}}});
        }
    }
    std::vector<int> slot(bones->bones.size(), -1);
    struct Hash
    {
        size_t operator()(const std::array<uint32_t, 8>& k) const
        {
            size_t h = 1469598103u;
            for (const uint32_t x : k)
            {
                h = (h ^ x) * 16777619u;
            }
            return h ^ h >> 15;
        }
    };
    std::unordered_map<std::array<uint32_t, 8>, uint32_t, Hash> seen;
    for (const Part& p : all)
    {
        Piece& piece = out.pieces.emplace_back(Piece{static_cast<uint32_t>(out.order.size()), static_cast<uint32_t>(p.corners.size()), p.picture});
        (void)piece;
        for (const Corner& c : p.corners)
        {
            std::array<uint32_t, 8> key;
            static_assert(sizeof(key) == sizeof(c.v));
            std::memcpy(key.data(), &c.v, sizeof(key));
            const auto [at, fresh] = seen.emplace(key, static_cast<uint32_t>(out.vertices.size()));
            if (fresh)
            {
                DDraw9::Skin::Vertex& v = out.vertices.emplace_back();
                v = {};
                std::memcpy(v.position, c.v.position, sizeof(v.position));
                std::memcpy(v.normal, c.v.normal, sizeof(v.normal));
                std::memcpy(v.uv, c.v.uv, sizeof(v.uv));
                const size_t n = std::min<size_t>(c.bones.size(), 4);
                float sum = 0.0f;
                for (size_t i = 0; i < n; ++i)
                {
                    sum += c.bones[i].second;
                }
                for (size_t i = 0; i < n; ++i)
                {
                    const uint32_t b = c.bones[i].first;
                    if (b >= slot.size())
                    {
                        return false;
                    }
                    if (slot[b] < 0)
                    {
                        slot[b] = static_cast<int>(out.bones.size());
                        out.bones.push_back(static_cast<uint8_t>(b));
                        for (const double x : bones->bones[b].rest.move)
                        {
                            out.pivots.push_back(static_cast<float>(x));
                        }
                    }
                    v.bones[i] = static_cast<uint8_t>(slot[b]);
                    v.weights[i] = sum > 0.0f ? c.bones[i].second / sum : i ? 0.0f : 1.0f;
                }
            }
            out.order.push_back(static_cast<uint16_t>(at->second));
        }
    }
    constexpr const char* kMarks[Body::kMarks] = {"Bip01 L Foot", "Bip01 L Toe0", "Bip01 R Foot", "Bip01 R Toe0", "Bip01 Head"};
    for (size_t i = 0; i < Body::kMarks; ++i)
    {
        const int b = bone(model, kMarks[i]);
        out.marks[i] = b >= 0 && b < Body::kNoBone ? static_cast<uint8_t>(b) : Body::kNoBone;
    }
    return out.vertices.size() < 65535 && !out.bones.empty() && out.bones.size() <= DDraw9::Skin::kMaxBones && bones->bones.size() < Body::kNoBone;
}

bool CrowdModels::Pack::clip(const std::string& model, uint32_t slot, float rate, const Body& of, Clip& out)
{
    const auto found = m_names.find(model + ".GRN");
    const Skeleton* const bones = skeleton(model);
    uint32_t number = 0;
    if (!bones || found == m_names.end() || slot > 255 || _fseeki64(m_file, m_records[found->second].at + 0x70ll + 4 * slot, SEEK_SET) ||
        std::fread(&number, 1, 4, m_file) != 4 || !number)
    {
        return false;
    }
    std::vector<uint8_t> bytes;
    if (!file(m_models + number, bytes))
    {
        return false;
    }
    const Tree tree(std::move(bytes));
    if (!tree.good())
    {
        return false;
    }
    struct Track
    {
        Curve move, turn, scale;
    };
    std::vector<std::string> channels;
    for (const int c : tree.all(tree.child(-1, kChannels), kChannel))
    {
        channels.push_back(tree.named(c));
    }
    std::map<std::string, Track> tracks;
    float seconds = 0.0f;
    for (const int n : tree.all(tree.under({kAnimations, kAnimation, kTracks}), kTrack))
    {
        const uint32_t channel = tree.at<uint32_t>(n, 0), shape = tree.at<uint32_t>(n, 8);
        Track t;
        Curve* const curves[3] = {&t.move, &t.turn, &t.scale};
        constexpr size_t kSizes[3] = {3, 4, 9};
        if (shape == 1)
        {
            uint32_t counts[3];
            size_t at = 52;
            for (size_t i = 0; i < 3; ++i)
            {
                curves[i]->kind = tree.at<uint32_t>(n, 12 + 4 * i);
                curves[i]->size = kSizes[i];
                counts[i] = tree.at<uint32_t>(n, 24 + 4 * i);
            }
            for (size_t i = 0; i < 3; ++i)
            {
                curves[i]->times = tree.array<float>(n, at, counts[i]);
                at += 4ull * counts[i];
            }
            for (size_t i = 0; i < 3; ++i)
            {
                curves[i]->keys = tree.array<float>(n, at, counts[i] * kSizes[i]);
                at += 4ull * counts[i] * kSizes[i];
            }
        }
        else
        {
            const std::vector<float> rows = tree.array<float>(n, 12);
            for (size_t r = 0; r + 17 <= rows.size(); r += 17)
            {
                size_t at = r + 1;
                for (size_t i = 0; i < 3; ++i)
                {
                    curves[i]->kind = 1;
                    curves[i]->size = kSizes[i];
                    curves[i]->times.push_back(rows[r]);
                    curves[i]->keys.insert(curves[i]->keys.end(), rows.begin() + at, rows.begin() + at + kSizes[i]);
                    at += kSizes[i];
                }
            }
        }
        if (!tree.good() || t.move.times.empty() || t.turn.times.empty() || t.scale.times.empty() || channel < 1 || channel > channels.size())
        {
            return false;
        }
        seconds = std::max(seconds, t.move.times.back());
        tracks.emplace(channels[channel - 1], std::move(t));
    }
    if (tracks.empty() || !(seconds > 0.05f) || seconds > 120.0f)
    {
        return false;
    }
    out.seconds = seconds;
    out.frames = static_cast<uint32_t>(std::max(static_cast<int>(std::lround(seconds * rate)), 6));
    std::vector<uint8_t> follows(of.bones);
    follows.insert(follows.end(), std::begin(of.marks), std::end(of.marks));
    const size_t columns = follows.size();
    std::vector<const Track*> track(bones->bones.size());
    for (size_t b = 0; b < track.size(); ++b)
    {
        const auto t = tracks.find(bones->bones[b].name);
        track[b] = t != tracks.end() ? &t->second : nullptr;
    }
    std::vector<Place> world(bones->bones.size());
    std::vector<std::array<double, 7>> all(out.frames * columns, {0, 0, 0, 1, 0, 0, 0});
    double reach = 1.0;
    for (uint32_t f = 0; f < out.frames; ++f)
    {
        const double when = static_cast<double>(seconds) * f / out.frames;
        for (size_t b = 0; b < world.size(); ++b)
        {
            const Skeleton::Bone& bone = bones->bones[b];
            Place own = bone.own;
            if (track[b])
            {
                double t[3], q[4], s[9];
                track[b]->move.at(when, false, t);
                track[b]->turn.at(when, true, q);
                track[b]->scale.at(when, false, s);
                own = placed(t, q, s);
            }
            world[b] = b ? world[bone.parent] * own : own;
        }
        for (size_t i = 0; i < columns; ++i)
        {
            const uint8_t b = follows[i];
            if (b == Body::kNoBone)
            {
                continue;
            }
            double turn[3][3];
            against(world[b], bones->bones[b].rest, turn);
            std::array<double, 4> q = quaternion(turn);
            std::array<double, 7>& p = all[f * columns + i];
            if (f)
            {
                const std::array<double, 7>& last = all[(f - 1) * columns + i];
                if (q[0] * last[0] + q[1] * last[1] + q[2] * last[2] + q[3] * last[3] < 0)
                {
                    q = {-q[0], -q[1], -q[2], -q[3]};
                }
            }
            std::copy(q.begin(), q.end(), p.begin());
            std::copy_n(world[b].move, 3, p.begin() + 4);
            reach = std::max({reach, std::abs(p[4]), std::abs(p[5]), std::abs(p[6])});
        }
    }
    out.unit = static_cast<float>(reach / 32767.0);
    out.poses.resize(all.size());
    for (size_t i = 0; i < all.size(); ++i)
    {
        for (int k = 0; k < 4; ++k)
        {
            out.poses[i].turn[k] = static_cast<int16_t>(std::lround(all[i][k] * 32767.0));
        }
        for (int k = 0; k < 3; ++k)
        {
            out.poses[i].place[k] = static_cast<int16_t>(std::lround(all[i][4 + k] / out.unit));
        }
    }
    return true;
}
