/*
 * Zero's facial poses for the photo mode, read from the player's own game
 * files when they are needed, so the repository holds none of them.
 *
 * The poses are FaceFX bone poses: for each pose, a list of face bones and
 * how far each moves and turns from its rest pose. The game keeps them in
 * the FaceFX asset Access Games made for Zero's cutscene face
 * (PL_00_demo_FaceFX_Asset), which the disc and the PSN release both carry
 * in PL_ALL_SF.XXX. facefx_reader.cpp describes the files.
 *
 * Reading takes about a millisecond (one compressed block of the package is
 * inflated), so it is done once, when the photo mode is first used. A file
 * that is missing or not the one this reader knows gives false and a
 * sentence; the caller then goes on without face poses.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace dod3photo {

/* The face bones a rig can have here (Zero's face has 38). */
constexpr int kFaceFxMaxBones = 64;

/* One bone's move in one pose, in the bone's parent space as the engine has
 * it. dp is added to the bone's translation. rv is a rotation, written as
 * its axis times its angle in radians, multiplied onto the bone's rotation
 * from the left: q' = rotation(rv) * q. A pose at weight w moves the bone by
 * w * dp and w * rv. */
struct FaceFxBoneDelta {
    uint8_t bone;   /* index into FaceFxPoses::bone_names */
    float dp[3];
    float rv[3];
};

/* One pose's entries in FaceFxPoses::deltas. */
struct FaceFxPoseRange {
    uint16_t offset;
    uint16_t count;
};

/* A pose the caller wants: the FaceFX node of that name, or that node
 * mirrored onto the other side of the face (each L_ bone's move given to its
 * R_ twin and the other way round). */
struct FaceFxPoseRequest {
    const char* node;
    bool mirrored;
};

/* Where the poses came from, for the log and the check tool. Offsets are in
 * bytes: the export's in the uncompressed package; the others from the start
 * of the FaceFX data inside the export. */
struct FaceFxSource {
    std::filesystem::path package;
    int export_index = 0;   /* 1-based, as UE3 numbers exports */
    uint64_t export_offset = 0;
    uint32_t export_size = 0;
    uint32_t archive_offset = 0;   /* the FaceFX data, from the export's start */
    uint32_t archive_size = 0;
    uint32_t bones_offset = 0;     /* the bone list, from the FaceFX data's start */
    uint32_t graph_offset = 0;     /* the face graph's nodes, from the same */
    uint32_t graph_nodes = 0;
};

struct FaceFxPoses {
    std::vector<std::string> bone_names;   /* the asset's face bones, in its order */
    std::vector<FaceFxPoseRange> ranges;   /* one per request, in the requests' order */
    std::vector<FaceFxBoneDelta> deltas;
    FaceFxSource source;
};

/* The poses asked for, from the installed game whose tree is `game_root`
 * (game/disc, the PS3_VFS_ROOT the game runs with). The package is looked
 * for where the game would load it from: the update's folder, a mod that is
 * switched on (game/mods), the disc's own folder. False, with one sentence in
 * *why, when none of them holds the asset as this reader knows it or a pose
 * asked for is missing; *out is left empty then. */
bool facefx_read_poses(const std::filesystem::path& game_root, const FaceFxPoseRequest* req, int n_req,
                       FaceFxPoses* out, std::string* why);

/* The steps facefx_read_poses takes, for the check tool. */

/* The FaceFX data of the asset in one package file. */
bool facefx_read_archive(const std::filesystem::path& package, std::vector<uint8_t>* archive, FaceFxSource* source,
                         std::string* why);

/* The poses asked for, from FaceFX data. Never reads outside [data, data + size). */
bool facefx_parse_poses(const uint8_t* data, size_t size, const FaceFxPoseRequest* req, int n_req, FaceFxPoses* out,
                        std::string* why);

}  // namespace dod3photo
