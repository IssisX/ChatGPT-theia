#pragma once
#include "physics.h"
#include "spatial_schedule.h"
#include <filesystem>
#include <span>
namespace impact {
struct SnapshotInfo {
    Params params;
    float time=0,h=0,contactMph=0;
    float baseline[4]{},diagnostics[4]{},diagnosticMeta[4]{};
    float escapedEnergy=0,escapedCorrection=0;
    float yaw=0,pitch=0,zoom=7.8f;
    uint32_t view=0;
    float cameraTargetX=0;
    float lastContactTime=0, encounterTime=0;
    uint32_t encounterCount=0;
};
struct SavedSnapshot { SnapshotInfo info; std::vector<Particle> particles; };
void saveSnapshot(const std::filesystem::path& path,const SnapshotInfo& info,std::span<const Particle> particles);
SavedSnapshot loadSnapshot(const std::filesystem::path& path);
}
