#include "ik/ik.h"
#include <math.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>

static double norm(ik_vec3_t v) {
    return sqrt(v.x*v.x + v.y*v.y + v.z*v.z);
}
static ik_vec3_t delta(ik_vec3_t a, ik_vec3_t b) {
    return ik.vec3.vec3(a.x-b.x, a.y-b.y, a.z-b.z);
}
static ik_vec3_t plus(ik_vec3_t a, ik_vec3_t b) {
    return ik.vec3.vec3(a.x+b.x, a.y+b.y, a.z+b.z);
}
static int bad(double x, double ref) {
    return !isfinite(x) || fabs(x - ref) > 1e-8;
}

struct setup {
    struct ik_solver_t* solver;
    struct ik_node_t *root, *mid, *tip;
    struct ik_effector_t* effector;
};

static struct setup make(double b, double a) {
    struct setup c;
    c.solver = ik.solver.create(IK_TWO_BONE);
    c.solver->flags = 0;
    c.root = c.solver->node->create(10);
    c.mid = c.solver->node->create_child(c.root, 11);
    c.tip = c.solver->node->create_child(c.mid, 12);
    c.root->position = ik.vec3.vec3(3., -1.2, .37);
    c.mid->position = ik.vec3.vec3(0., b, 0.);
    c.tip->position = ik.vec3.vec3(a, 0., 0.);
    c.effector = c.solver->effector->create();
    c.solver->effector->attach(c.effector, c.tip);
    ik.solver.set_tree(c.solver, c.root);
    if (ik.solver.rebuild(c.solver) != IK_OK) exit(5);
    return c;
}
static void pose(struct setup c, double b, double a, int straight) {
    c.mid->position = plus(c.root->position, ik.vec3.vec3(0, b, 0));
    c.tip->position = plus(c.mid->position, straight ? ik.vec3.vec3(0,a,0) : ik.vec3.vec3(a,0,0));
}

static int trial(double b, double a, double x, double y, double z, int straight) {
    struct setup c = make(b, a);
    pose(c, b, a, straight);
    ik_vec3_t origin = c.root->position;
    const ik_vec3_t target_offset = ik.vec3.vec3(x,y,z);
    c.effector->target_position = plus(origin, target_offset);
    const int result = ik.solver.solve(c.solver);
    double d = norm(target_offset);
    double limit = fmin(a+b, fmax(fabs(a-b), d));
    int fails = result != IK_OK;
    fails += bad(norm(delta(c.root->position, origin)), 0.0);
    fails += bad(norm(delta(c.mid->position, origin)), b);
    fails += bad(norm(delta(c.tip->position, c.mid->position)), a);
    fails += bad(norm(delta(c.tip->position, origin)), limit);
    fails += bad(norm(delta(c.tip->position, c.effector->target_position)), fabs(limit-d));

    if (d > 0 && fabs(a-b) < d && d < a+b) {
        ik_vec3_t knee = delta(c.mid->position, origin);
        double offplane = knee.y - (knee.x*x + knee.y*y + knee.z*z) * y/(d*d);
        if (fabs(x)+fabs(z) > 1e-6 && offplane < -1e-9) fails++;
    }
    ik.solver.destroy(c.solver);
    return fails;
}

static double benchmark(int repeat) {
    const double b = 1.30, a = 0.84;
    struct setup c = make(b, a);
    double check = 0.0;
    ik_vec3_t goals[127];
    pose(c,b,a,0);
    const ik_vec3_t mid_start = c.mid->position, tip_start = c.tip->position;
    for (int i = 0; i < 127; ++i)
        goals[i] = plus(c.root->position, ik.vec3.vec3(.6 + i/701.0, .9 - i/953.0, .03 + i/3101.0));

    const clock_t begin = clock();
    for (int i = 0; i < repeat; ++i) {
        c.mid->position = mid_start;
        c.tip->position = tip_start;
        c.effector->target_position = goals[i % 127];
        ik.solver.solve(c.solver);
        check += c.mid->position.x + c.tip->position.y;
    }
    double seconds = (double)(clock() - begin) / CLOCKS_PER_SEC;
    if (!isfinite(check)) exit(7);
    ik.solver.destroy(c.solver);
    return seconds;
}

int main(int argc, char **argv) {
    if (argc != 3 || ik.init() != IK_OK) return 2;
    FILE *input = fopen(argv[1], "r");
    if (!input) return 3;
    double a,b,x,y,z;
    int failures = 0;
    while (fscanf(input, "%lf %lf %lf %lf %lf", &b,&a,&x,&y,&z) == 5) {
        failures += trial(b,a,x,y,z,0);
        failures += trial(b,a,x,y,z,1);
    }
    fclose(input);
    const double secs = benchmark(atoi(argv[2]));
    printf("%d %.10g\n", failures, secs);
    ik.deinit();
    return 0;
}
