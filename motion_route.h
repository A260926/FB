#pragma once

#include <limits>
#include <utility>
#include <vector>

#include "vec.h"
#include "quat.h"

struct database;

namespace motion_route
{

struct se2
{
    double x = 0;
    double z = 0;
    double yaw = 0;
};

struct request
{
    int start_frame = 0;
    se2 placement;
    std::vector<std::vector<int>> candidates;
    std::vector<std::vector<float>> queries;
    std::vector<se2> targets;
    double feature_weight = 1;
    double position_weight = 1;
    double heading_weight = 1;
    double seam_position_weight = 1;
    double seam_velocity_weight = 1;
    double jump_cost = 0;
    size_t expansion_budget = 100000;
};

struct result
{
    bool has_route = false;
    bool optimal = false;
    double cost = std::numeric_limits<double>::infinity();
    double lower_bound = 0;
    size_t expanded = 0;
    std::vector<int> frames;
    std::vector<se2> placements;
    std::vector<se2> world_roots;
};

result solve(const database& db,
             const std::vector<std::pair<int,int>>& jumps,
             const request& req);

void sample(const database& db,
            int frame,
            se2 placement,
            std::vector<vec3>& model_positions,
            std::vector<quat>& model_rotations);

}
