// Local +Y is the contact normal. The substrate cuts the skirts at y=0.
// UV0 carries the material index, UV1 carries material-space coordinates.
typedef struct {
    Vector3 p, n;
    Vector2 uv;
    float shade;
} DebrisVertex;

static void Debris_Triangle(Mesh *m, int *cursor, int type, float facet,
                            DebrisVertex a, DebrisVertex b, DebrisVertex c)
{
    Vector3 face = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b.p, a.p), Vector3Subtract(c.p, a.p)));
    DebrisVertex v[3] = {a, b, c};
    if (Vector3DotProduct(face, Vector3Add(a.n, Vector3Add(b.n, c.n))) < 0.0f) {
        face = Vector3Negate(face);
        v[1] = c;
        v[2] = b;
    }
    for (int k = 0; k < 3; ++k) {
        const int i = (*cursor)++;
        const unsigned char g = (unsigned char)Clamp(v[k].shade * 255.0f, 0, 255);
        const Vector3 n = Vector3Normalize(Vector3Lerp(v[k].n, face, facet));
        Nature_SetVertex(m, i, v[k].p, n, (float)type, 0, (Color){g,g,g,255});
        Nature_SetUv2(m, i, v[k].uv.x, v[k].uv.y);
    }
}

// Irregular shoulders and an offset crown. Smooth the worn edges but keep
// changes of plane across the fracture faces. Moss grows in overlapping lobes.
static void Debris_Dome(Mesh *m, int *cursor, int type, float x, float z, float size, float phase)
{
    enum { SIDES = 11 };
    const bool moss = type == MAP_DEBRIS_MOSS;
    const float facet = moss ? 0.16f : 0.40f;
    const float rx = 0.048f * size, rz = 0.035f * size, h = (moss ? 0.014f : 0.025f) * size;
    DebrisVertex ring[3][SIDES];
    const float radii[] = {0.82f, 1.0f, 0.69f};
    const float levels[] = {-0.52f, 0.29f, 0.83f};
    for (int j = 0; j < 3; j++) {
        for (int i = 0; i < SIDES; i++) {
            float a = i * (2*PI/SIDES) + phase + 0.13f * j;
            float r = radii[j] * (1 + 0.105f*sinf(3*a) + 0.073f*cosf(5*a + phase));
            float u = cosf(a)*r, v = sinf(a)*r;
            float y = levels[j] + 0.09f*sinf(2*a+phase) + 0.085f*u;
            Vector3 p = {x + rx*(u + 0.14f*y), h*y, z + rz*(v - 0.12f*y)};
            Vector3 n = Vector3Normalize((Vector3){u*h/rx, y-0.16f, v*h/rz});
            ring[j][i] = (DebrisVertex){p, n, {u,v}, 0.56f + 0.43f*Clamp(y+0.17f,0,1)};
        }
    }
    DebrisVertex top = {{x+0.23f*rx, h, z-0.09f*rz}, {0,1,0}, {0.23f,-0.09f}, 1};
    DebrisVertex bottom = {{x,-0.62f*h,z}, {0,-1,0}, {0,0}, 0.54f};
    for (int i = 0; i < SIDES; i++) {
        int k = (i+1)%SIDES;
        Debris_Triangle(m,cursor,type,facet,top,ring[2][k],ring[2][i]);
        Debris_Triangle(m,cursor,type,facet,bottom,ring[0][i],ring[0][k]);
        for (int j = 0; j < 2; j++) {
            Debris_Triangle(m,cursor,type,facet,ring[j][i],ring[j+1][i],ring[j][k]);
            Debris_Triangle(m,cursor,type,facet,ring[j][k],ring[j+1][i],ring[j+1][k]);
        }
    }
}

static Mesh Debris_BuildDomeMesh(int type)
{
    bool moss = type == MAP_DEBRIS_MOSS;
    Mesh m = Nature_AllocMesh(3 * 6 * 11 * (moss ? 3 : 1));
    if (!m.vertices) return m;
    int cursor = 0;
    Debris_Dome(&m,&cursor,type,0,0,1,0);
    if (moss) {
        Debris_Dome(&m,&cursor,type,-0.041f,0.011f,0.69f,0.7f);
        Debris_Dome(&m,&cursor,type,0.026f,0.032f,0.58f,1.2f);
    }
    return m;
}

// Tapered woody segments with exposed end grain, also used for the petiole.
static void Debris_Stem(Mesh *m, int *cursor, Vector3 start, Vector3 end, float r0, float r1)
{
    Vector3 axis = Vector3Normalize(Vector3Subtract(end,start));
    Vector3 side = Vector3Normalize(Vector3CrossProduct(axis,(Vector3){0,1,0}));
    Vector3 up = Vector3CrossProduct(side,axis);
    DebrisVertex a[7], b[7];
    for (int i = 0; i <= 6; ++i) {
        float angle = (i%6) * (PI/3);
        Vector3 n = Vector3Add(Vector3Scale(side,cosf(angle)),Vector3Scale(up,sinf(angle)));
        a[i] = (DebrisVertex){Vector3Add(start,Vector3Scale(n,r0)),n,{i/6.0f,0},0.77f+0.20f*n.y};
        b[i] = (DebrisVertex){Vector3Add(end,Vector3Scale(n,r1)),n,{i/6.0f,1},0.80f+0.20f*n.y};
    }
    for (int i = 0; i < 6; ++i) {
        Debris_Triangle(m,cursor,MAP_DEBRIS_TWIG,0.32f,a[i],b[i],a[i+1]);
        Debris_Triangle(m,cursor,MAP_DEBRIS_TWIG,0.32f,b[i],b[i+1],a[i+1]);
        Debris_Triangle(m,cursor,MAP_DEBRIS_TWIG,1,(DebrisVertex){start,Vector3Negate(axis),{0,0},1},a[i],a[i+1]);
        Debris_Triangle(m,cursor,MAP_DEBRIS_TWIG,1,(DebrisVertex){end,axis,{0,1},1},b[i],b[i+1]);
    }
}

static Mesh Debris_BuildTwigMesh(void)
{
    Mesh m = Nature_AllocMesh(3*24*4);
    if (!m.vertices) return m;
    int cursor = 0;
    Vector3 joint = {-0.012f,0.009f,0.006f}, bend = {0.051f,0.005f,-0.007f};
    Debris_Stem(&m,&cursor,(Vector3){-0.113f,0.005f,-0.013f},joint,0.007f,0.0056f);
    Debris_Stem(&m,&cursor,joint,bend,0.0058f,0.0045f);
    Debris_Stem(&m,&cursor,bend,(Vector3){0.104f,0.002f,-0.006f},0.0046f,0.0027f);
    Debris_Stem(&m,&cursor,joint,(Vector3){0.039f,0.004f,0.061f},0.004f,0.0018f);
    return m;
}

static Mesh Debris_BuildLeafMesh(void)
{
    enum { ROWS = 9 };
    Mesh m = Nature_AllocMesh(3*(4*(ROWS-1)+24));
    if (!m.vertices) return m;
    int cursor = 0;
    DebrisVertex row[ROWS][3];
    for (int i = 0; i < ROWS; ++i) {
        float t = (float)i/(ROWS-1);
        float arch = sinf(PI*t);
        float width = 0.00055f + 0.034f * powf(fmaxf(arch,0),0.72f) * (1.18f-0.48f*t);
        for (int k = 0; k < 3; ++k) {
            float u = k-1.0f;
            float lift = u*u * (0.006f + 0.0045f*sinf(7*t+u));
            Vector3 p = {u*width + 0.006f*arch, 0.001f + lift*arch + 0.012f*t*t*t, 0.132f*t-0.064f};
            Vector3 n = Vector3Normalize((Vector3){-0.3f*u,1,-0.25f*t*t});
            row[i][k] = (DebrisVertex){p,n,{u,t},1.0f-0.14f*u*u};
        }
    }
    for (int i = 1; i < ROWS; ++i) for (int k = 0; k < 2; ++k) {
        Debris_Triangle(&m,&cursor,MAP_DEBRIS_LEAF,0.45f,row[i-1][k],row[i][k],row[i][k+1]);
        Debris_Triangle(&m,&cursor,MAP_DEBRIS_LEAF,0.45f,row[i-1][k],row[i][k+1],row[i-1][k+1]);
    }
    Debris_Stem(&m,&cursor,(Vector3){-0.004f,0.001f,-0.087f},row[0][1].p,0.0012f,0.0015f);
    return m;
}
