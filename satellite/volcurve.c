/*
 * Even volume steps.  The stock speaker curve is coarse and uneven, so the
 * mixer (MainVolume) is set to the nearest measured curve point that is not
 * louder than the requested volume, and the remaining attenuation is done in
 * software on the PCM samples.  The curve is the Echo Dot (2nd gen) curve from
 * echo-dot-assist, used as a stand-in until the Echo gen 1 curve is measured.
 */
#include <math.h>
#include <stddef.h>

#include "sat.h"

struct vpoint {
    int v;
    float db;
};

static const struct vpoint curve[] = {
    { 0, -60.0f }, { 5, -47.3f }, { 10, -40.6f }, { 20, -35.7f },
    { 30, -30.5f }, { 40, -26.5f }, { 50, -22.4f }, { 60, -19.5f },
    { 70, -18.4f }, { 80, -14.0f }, { 90, -10.0f }, { 100, 0.0f },
};
#define NCURVE (sizeof(curve) / sizeof(curve[0]))

static float curve_db(int v)
{
    if (v <= curve[0].v)
        return curve[0].db;
    if (v >= curve[NCURVE - 1].v)
        return curve[NCURVE - 1].db;
    for (size_t i = 1; i < NCURVE; i++) {
        if (v <= curve[i].v) {
            float t = (float)(v - curve[i - 1].v) / (float)(curve[i].v - curve[i - 1].v);
            return curve[i - 1].db + t * (curve[i].db - curve[i - 1].db);
        }
    }
    return curve[NCURVE - 1].db;
}

/* Lowest curve point whose attenuation is at least the desired one. */
static int curve_at(float db)
{
    for (size_t i = 0; i < NCURVE; i++)
        if (curve[i].db >= db)
            return curve[i].v;
    return 100;
}

static float want_db(int v)
{
    if (v <= 0)
        return -INFINITY;
    if (v >= 100)
        return 0.0f;
    return -50.0f * (float)(100 - v) / 99.0f;
}

int sat_volume_mix_target(int v)
{
    if (v <= 0)
        return 0;
    if (v >= 100)
        return 100;
    return curve_at(want_db(v));
}

float sat_volume_gain(int v)
{
    if (v <= 0)
        return 0.0f;
    if (v >= 100)
        return 1.0f;
    int target = sat_volume_mix_target(v);
    float db = want_db(v) - curve_db(target);
    if (db > 0.0f)
        db = 0.0f;
    float g = powf(10.0f, db / 20.0f);
    if (g < 0.0f)
        g = 0.0f;
    if (g > 1.0f)
        g = 1.0f;
    return g;
}
