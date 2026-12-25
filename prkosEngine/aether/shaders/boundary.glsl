// The last rows of the storage buffer contain radial surveys shared by each burst.
// Row zero means unrestricted. Remaining tables start with centre and ray count.
bool beyondBoundary(int start, vec2 point) {
    if (start == 0) return false;
    vec4 info = rows[start];
    vec2 delta = point - info.xy;
    float r2 = dot(delta, delta);
    if (r2 == 0.0) return false;
    float angle = atan(delta.y, delta.x) / 6.28318530718;
    int ray = int((angle + 1.0) * info.z + 0.5) % int(info.z);
    float limit = rows[start + 1 + ray / 4][ray % 4];
    return r2 > limit * limit;
}
