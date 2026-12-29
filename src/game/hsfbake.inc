/* Static baking (port, included by hsfdraw.c): the parts of a rigid model that never move relative to it are merged once into a few big meshes
 * in the model's own space, one per material and cell, and drawn with the model's matrix through the same ObjDraw/FaceDraw as any object.
 * So lights, shadow and projection textures, texture animation and material changes stay the game's own.
 *
 * What is baked: opaque and cut-out meshes (nothing that Hu3DDrawPost sorts), no hooks, billboards, bump maps, skin, shapes or clusters.
 * How it is known that a part stands still: every node's transform, flags and constant attributes are compared with a copy at every draw of the
 * model, and writes to the baked meshes' vertices are seen through the data cache calls (Hu3DBakeWrite). A node that changed leaves the bake at
 * once (its meshes are drawn the old way in the same picture) and for good; what is left of its batches is baked again a little later.
 * Used in the camera passes of Hu3DExec only; shadow and reflection passes draw the objects as before.
 *
 * Switches: MP5_STATIC_BAKE=0 off (default 1); MP5_STATIC_BAKE_MB=n pool size (default 6); MP5_STATIC_BAKE_LOG=1 a line per model baked and
 * per event, 2 also every reason, MP5_STATIC_BAKE_BREAK=n takes a mesh out of every bake each n steps (test), MP5_STATIC_BAKE_TRIS=n most triangles of a batch that is still split by place (default 700). */

#define BAKE_ST_WATCH 0   /* waiting for the parts to stand still */
#define BAKE_ST_BUILD 1   /* batches are being made, some every step */
#define BAKE_ST_ON 2
#define BAKE_ST_DEAD 3    /* not worth it or not possible */
#define BAKE_SETTLE 12    /* draws without a change before a bake */
#define BAKE_BUILDS_MAX 12
#define BAKE_STEP_TRIS 3000 /* triangles merged per draw of a model */
#define BAKE_F_SKIP 1     /* the node's meshes are in batches that are drawn */
#define BAKE_F_PRUNE 2    /* nothing in the whole subtree is left to draw */
#define BAKE_CONST_WATCH (~(u32)(HU3D_CONST_FORCE_POSX|HU3D_CONST_FORCE_POSY|HU3D_CONST_FORCE_POSZ|HU3D_CONST_FORCE_ROTX|HU3D_CONST_FORCE_ROTY|HU3D_CONST_FORCE_ROTZ))
#define BAKE_CONST_NO (HU3D_CONST_XLU|HU3D_CONST_KCOLOR_XLU|HU3D_CONST_ALTBLEND|HU3D_CONST_LOCK|HU3D_CONST_XLUVERTEX|HU3D_CONST_NEAR \
    |HU3D_CONST_MATHOOK|HU3D_CONST_REFLECTMODEL)
#define BAKE_MODEL_NO (HU3D_ATTR_HOOKFUNC|HU3D_ATTR_PARTICLE|HU3D_ATTR_HOOK|HU3D_ATTR_ZCMP_OFF|HU3D_ATTR_CAMERA)

typedef struct BakeWatch_s {
    const HSFTRANSFORM *tr;
    HSFCONSTDATA *cd;
    HSFOBJECT *obj;
    HSFTRANSFORM v;
    u32 flags, attr;
    s16 hook;
    u16 idx;
} BAKEWATCH;

typedef struct BakePart_s {      /* one material of one mesh at one place of the tree; its number is the place in the tree walk */
    HSFOBJECT *obj;
    u16 unit;                    /* node whose drawing it is part of: the mesh, or the replica node above it */
    u16 mat;
    u8 dyn;                      /* something above it moves, or it cannot be baked */
    u8 hid;                      /* not shown: nothing to draw while it stands still */
    u8 alpha;
    u32 key;
    u32 tris;
    double m[3][4];              /* to model space, of the last full scan */
    s32 cls;                     /* the class (one material) its triangles are baked in, 0 = none; whole classes are made and dropped */
} BAKEPART;

typedef struct BakeItem_s {      /* one face (a strip is one) on its way into a batch */
    HuVecF c;
    u16 part, face;
    u32 tris;
} BAKEITEM;

typedef struct BakePair_s {
    HSFMATERIAL *mat, *rep;
    HSFATTRIBUTE *attr, *repAttr;
} BAKEPAIR;

typedef struct BakeBatch_s {
    u8 used, ok, alpha;
    s32 cls;
    u16 first;                   /* lowest part number: the drawing order */
    s32 partNum;
    u16 *part;
    s32 pairNum;
    BAKEPAIR *pair;
    void *mem;
    u32 tris;
    HuVecF c, h;
    HSFOBJECT obj;
    HSFCONSTDATA cd;
    HSFDRAWDATA dd;
    HSFFACE face[1];
    HSFBUFFER buf[5];
} BAKEBATCH;

struct BakeModel_s {
    HU3DMODEL *modelP;
    HSFDATA *hsf;
    HSFOBJECT *object;
    s32 objNum;
    u8 state, motF, full;
    u8 builds;
    s32 still;
    s32 watchNum;
    BAKEWATCH *watch;
    u8 *f, *dyn, *matOwn;        /* per node: flags, moves; per material: only merged with itself */
    s32 partNum, partMax;
    BAKEPART *part;
    s32 batchNum, batchMax;
    BAKEBATCH **batch;           /* drawing order: opaque, then cut-outs */
    s32 clsNext, clsFirst, clsCur;
    /* clsNext: next class number; clsFirst: first one of the bake under way; clsCur: the one being made */
    s32 *jobEnd, jobNum, jobCur; /* batches still to be made: item[jobEnd[n-1]..jobEnd[n]] each */
    BAKEITEM *item;
    const u8 *lo, *hi;           /* the baked meshes' vertex data lies in here */
    volatile u32 written;
    const u8 *wLo[4], *wHi[4];
};

static BAKEMODEL *bakeTbl[HU3D_MODEL_MAX];
/* bakeCur: the model whose tree is being walked, while its batches stand in for its meshes */
static s32 bakeOn = -1, bakeLog, bakeCellTris = 700, bakeBreakTest;
static BAKEMODEL *bakeAll[HU3D_MODEL_MAX];  /* the entries of bakeTbl that exist, without the gaps: a write asks only these (they are never freed) */
static volatile s32 bakeAllNum;
u32 Hu3DBakeStats[4];            /* batches drawn, batches culled, objects left out, breaks */

/* ---- memory: one block registered with GX (so that a write notification reaches the vertex cache), first fit; a block is used again only when the
 * pictures that read it are done ---- */
typedef struct BakeMem_s { struct BakeMem_s *next; u32 size; u32 freeAt; u32 used; u32 pad[4]; } BAKEMEM;
static u8 *bakePool;
static u32 bakePoolSize;
static BAKEMEM *bakeMem;
extern u32 GlobalCounter;
u32 gxglue_add_region(void *host, u32 size);

static BOOL BakePoolInit(void)
{
    const char *e;
    if(bakePool) {
        return bakePoolSize != 0;
    }
    e = getenv("MP5_STATIC_BAKE_MB");
    bakePoolSize = (e && *e) ? (u32)atoi(e) << 20 : 6u << 20;
    bakePool = malloc(bakePoolSize + 4096);
    if(!bakePool) {
        bakePool = (u8 *)1;
        bakePoolSize = 0;
        PortOptOff("static bake", "no memory for its pool");
        return FALSE;
    }
    bakePool = (u8 *)(((uintptr_t)bakePool + 4095) & ~(uintptr_t)4095);
    if(gxglue_add_region(bakePool, bakePoolSize) == 0xFFFFFFFFu) {
        PortOptOff("static bake", "the renderer has no window left for its pool");
        bakePoolSize = 0;
        return FALSE;
    }
    bakeMem = (BAKEMEM *)bakePool;
    memset(bakeMem, 0, sizeof *bakeMem);
    bakeMem->size = bakePoolSize - sizeof(BAKEMEM);
    return TRUE;
}

static BOOL BakeMemIsFree(const BAKEMEM *m)
{
    return !m->used && (m->freeAt == 0 || GlobalCounter - m->freeAt > 30);
}

static void *BakeAlloc(u32 size)
{
    BAKEMEM *m;
    if(!BakePoolInit()) {
        return NULL;
    }
    size = (size + 31) & ~31u;
    for(m=bakeMem; m; m=m->next) {
        if(!BakeMemIsFree(m)) {
            continue;
        }
        while(m->next && BakeMemIsFree(m->next)) {
            m->size += m->next->size + sizeof(BAKEMEM);
            m->next = m->next->next;
        }
        if(m->size < size) {
            continue;
        }
        if(m->size - size > 1024) {
            BAKEMEM *n = (BAKEMEM *)((u8 *)(m+1) + size);
            memset(n, 0, sizeof *n);
            n->next = m->next;
            n->size = m->size - size - sizeof(BAKEMEM);
            m->next = n;
            m->size = size;
        }
        m->used = 1;
        m->freeAt = 0;
        return m+1;
    }
    return NULL;
}

static void BakeFree(void *p)
{
    if(p) {
        BAKEMEM *m = (BAKEMEM *)p - 1;
        m->used = 0;
        m->freeAt = GlobalCounter ? GlobalCounter : 1;
    }
}

/* ---- the model's life ---- */
static void BakeBatchDrop(BAKEBATCH *t)
{
    BakeFree(t->mem);
    free(t->part);
    free(t->pair);
    t->part = NULL;
    t->pair = NULL;
    t->mem = NULL;
    t->used = t->ok = 0;
}

static void BakeClassDrop(BAKEMODEL *b, s32 cls)
{
    s32 i;
    for(i=0; i<b->partNum; i++) {
        if(b->part[i].cls == cls) {
            b->part[i].cls = 0;
        }
    }
    for(i=0; i<b->batchNum; i++) {
        if(b->batch[i]->used && b->batch[i]->cls == cls) {
            BakeBatchDrop(b->batch[i]);
        }
    }
}

static void BakeJobsEnd(BAKEMODEL *b)
{
    free(b->jobEnd);
    free(b->item);
    b->jobEnd = NULL;
    b->item = NULL;
    b->jobNum = b->jobCur = 0;
}

static void BakeReset(BAKEMODEL *b)
{
    s32 i;
    for(i=0; i<b->batchNum; i++) {
        if(b->batch[i]->used) {
            BakeBatchDrop(b->batch[i]);
        }
        free(b->batch[i]);
    }
    free(b->batch);
    free(b->watch);
    free(b->f);
    free(b->dyn);
    free(b->matOwn);
    free(b->part);
    BakeJobsEnd(b);
    b->batch = NULL; b->watch = NULL; b->f = b->dyn = b->matOwn = NULL; b->part = NULL;
    b->batchNum = b->batchMax = b->watchNum = b->partNum = b->partMax = 0;
    b->clsNext = b->clsFirst = 1;
    b->lo = b->hi = NULL; /* first: no more writes noted */
    b->written = 0;
    b->still = 0;
    b->builds = 0;
}

void Hu3DBakeKill(HU3DMODELID modelId)
{
    BAKEMODEL *b = bakeTbl[modelId];
    if(b && b->hsf) {
        BakeReset(b); /* the entry itself stays: another thread may be reading it (Hu3DBakeWrite) */
        b->hsf = NULL;
        b->state = BAKE_ST_DEAD;
    }
}

/* any thread: [p, p+n) was written by the CPU. Only remembers it. */
void Hu3DBakeWrite(const void *p, u32 n)
{
    const u8 *lo = p, *hi = lo + n;
    s32 i, k, num = __atomic_load_n(&bakeAllNum, __ATOMIC_ACQUIRE);
    for(i=0; i<num; i++) {
        BAKEMODEL *b = bakeAll[i];
        if(lo >= b->hi || hi <= b->lo) {
            continue;
        }
        k = __sync_fetch_and_add(&b->written, 1);
        if(k < 4) {
            b->wLo[k] = lo;
            b->wHi[k] = hi;
        }
    }
}

static BOOL BakeSolidBitmap(HSFBITMAP *bmp)
{
    s32 i, n;
    switch(bmp->dataFmt) {
        case HSF_BMPFMT_RGB565:
        case HSF_BMPFMT_CI_RGB565:
            return TRUE;
        case HSF_BMPFMT_CI_RGB5A3:
            for(i=0, n=bmp->palSize; i<n; i++) {
                if(!(((const u8 *)bmp->palData)[i*2] & 0x80)) { /* big endian: the first byte holds the opaque bit */
                    return FALSE;
                }
            }
            return TRUE;
        default:
            return FALSE;
    }
}

typedef struct { double m[3][4]; } BAKEMTX;

static void BakeTrs(BAKEMTX *out, const BAKEMTX *parent, const HSFTRANSFORM *t)
{
    Mtx l;
    s32 r, c;
    E2BuildTrsMtx(l, (Vec *)&t->pos, (Vec *)&t->rot, (Vec *)&t->scale);
    for(r=0; r<3; r++) {
        for(c=0; c<4; c++) {
            out->m[r][c] = parent->m[r][0]*l[0][c] + parent->m[r][1]*l[1][c] + parent->m[r][2]*l[2][c] + (c == 3 ? parent->m[r][3] : 0.0);
        }
    }
}

static u32 BakeFaceTris(const HSFFACE *face)
{
    switch(face->type & 7) {
        case 2: return 1;
        case 3: return 2;
        case 4: return face->strip.count + 1;
    }
    return 0;
}

static BAKEPART *BakePartAdd(BAKEMODEL *b)
{
    if(b->partNum == b->partMax) {
        s32 n = b->partMax ? b->partMax*2 : 256;
        BAKEPART *p = realloc(b->part, n*sizeof(BAKEPART));
        if(!p || n > 32768) {
            return NULL;
        }
        memset(p + b->partMax, 0, (n - b->partMax)*sizeof(BAKEPART));
        b->part = p;
        b->partMax = n;
    }
    return &b->part[b->partNum++];
}

static BOOL BakeMeshCan(BAKEMODEL *b, HSFOBJECT *o)
{
    HSFCONSTDATA *cd = o->constData;
    HSFMESH *m = &o->mesh;
    if(!cd || cd->hookMdlId != HU3D_MODELID_NONE || (cd->attr & BAKE_CONST_NO) || (o->flags & HSF_MATERIAL_BBOARD)) {
        return FALSE;
    }
    if(m->cenvNum || m->shapeNum || m->clusterNum || !m->face || !m->vertex || !m->normal || !m->material || !m->vertex->data || !m->normal->data) {
        return FALSE;
    }
    (void)b;
    /* m427: this wall of the first river piece lies exactly in the plane of the piece behind it.  Drawn with the same matrices the later one wins
     * everywhere; merged, the last bit of the depth differs and the two flicker through each other. */
    if(omcurovl == DLL_m427dll && strcmp(o->name, "00al") == 0) {
        return FALSE;
    }
    return TRUE;
}

static BOOL BakeHidden(HSFOBJECT *o, const HSFTRANSFORM *t)
{
    HSFCONSTDATA *cd = o->constData;
    return (o->flags & HSF_MATERIAL_DISPOFF) || (cd && (cd->attr & HU3D_CONST_DISPOFF)) || (t->scale.x == 0.0f && t->scale.y == 0.0f && t->scale.z == 0.0f);
}

/* The walk of objCall, with the same matrices. Numbers the parts; with b->full also fills in matrix, box and kind. */
static s32 bakeScanN;
static BOOL bakeScanFail;
static void BakeScan(BAKEMODEL *b, HSFOBJECT *o, const BAKEMTX *parent, BOOL cancel, s32 unit, BOOL dyn, s32 depth)
{
    s32 idx = o - b->object, i, k, r;
    const HSFTRANSFORM *t = b->motF ? &o->mesh.curr : &o->mesh.base;
    BAKEMTX own;
    const BAKEMTX *m = parent;

    if(idx < 0 || idx >= b->objNum || depth > 64) {
        bakeScanFail = TRUE;
        return;
    }
    if(b->dyn[idx]) {
        dyn = TRUE;
    }
    switch(o->type) {
        case HSF_OBJ_REPLICA:
            if(b->full) {
                BakeTrs(&own, parent, t);
                m = &own;
            }
            BakeScan(b, o->mesh.replica, m, TRUE, unit < 0 ? idx : unit, dyn, depth+1);
            return;
        case HSF_OBJ_NULL2:
        case HSF_OBJ_NULL1:
        case HSF_OBJ_NULL3:
        case HSF_OBJ_ROOT:
        case HSF_OBJ_JOINT:
        case HSF_OBJ_MAP:
        case HSF_OBJ_MESH:
            break;
        default:
            return;
    }
    if(!cancel && b->full) {
        BakeTrs(&own, parent, t);
        m = &own;
    }
    if(o->type == HSF_OBJ_MESH) {
        HSFCONSTDATA *cd = o->constData;
        BOOL can, hid;
        if(cd && (cd->attr & HU3D_CONST_LOCK)) {
            dyn = TRUE;
        }
        hid = BakeHidden(o, t);
        can = !dyn && (hid || BakeMeshCan(b, o));
        if(cd) {
            HSFFACE *face = o->mesh.face ? o->mesh.face->data : NULL;
            s32 first = bakeScanN, faceNum = o->mesh.face ? o->mesh.face->count : 0;
            /* one part per material, in the order the materials first appear */
            for(i=0; i<faceNum; i++) {
                s32 mat = face[i].mat & 0xFFF;
                BAKEPART *p;
                for(k=first; k<bakeScanN; k++) {
                    if(b->part[k].mat == mat) {
                        break;
                    }
                }
                if(k == bakeScanN) {
                    if(k == b->partNum && !BakePartAdd(b)) {
                        bakeScanFail = TRUE;
                        return;
                    }
                    bakeScanN++;
                    p = &b->part[k];
                    p->obj = o;
                    p->mat = mat;
                    p->unit = unit < 0 ? idx : unit;
                    p->tris = 0;
                    p->dyn = !can;
                    p->hid = hid;
                    if(can && b->full && !hid) {
                        HSFMATERIAL *matP = &o->mesh.material[mat];
                        for(r=0; r<3; r++) {
                            memcpy(p->m[r], m->m[r], sizeof p->m[r]);
                        }
                        p->alpha = 0;
                        p->key = (matP->attrNum ? (u32)(uintptr_t)o->mesh.attribute[matP->attr[0]].bitmap : 0) ^ matP->flags ^ o->flags*31
                            ^ matP->vtxMode ^ (matP->color[0]<<8) ^ (matP->color[1]<<16) ^ (matP->color[2]<<24);
                        for(r=0; r<(s32)matP->attrNum; r++) {
                            HSFATTRIBUTE *a = &o->mesh.attribute[matP->attr[r]];
                            if(a->nbtTpLvl != 0.0f || !a->bitmap) {
                                p->dyn = 1;
                            } else if(a->animWorkP || !BakeSolidBitmap(a->bitmap)) {
                                p->alpha = 1;
                            }
                        }
                        if(matP->vtxMode == 5 && !o->mesh.color) {
                            p->dyn = 1;
                        }
                    }
                }
                b->part[k].tris += BakeFaceTris(&face[i]);
            }
        }
        if(cd && cd->hookMdlId != HU3D_MODELID_NONE) {
            b->f[unit < 0 ? idx : unit] |= 0x80; /* a model hangs here: always walked */
        }
        if(!can) {
            b->f[unit < 0 ? idx : unit] |= 0x40;
        }
    }
    for(i=0; i<(s32)o->mesh.childNum; i++) {
        BakeScan(b, o->mesh.child[i], m, FALSE, unit, dyn, depth+1);
    }
}

/* flags of the nodes from the batches that are good */
static BOOL BakePruneWalk(BAKEMODEL *b, HSFOBJECT *o, s32 depth)
{
    s32 idx = o - b->object, i;
    BOOL all;
    if(o->type == HSF_OBJ_REPLICA) {
        all = (b->f[idx] & BAKE_F_SKIP) != 0;
    } else if(o->type == HSF_OBJ_CAMERA || o->type == HSF_OBJ_LIGHT || o->type > HSF_OBJ_MAP) {
        return TRUE;
    } else {
        all = (o->type != HSF_OBJ_MESH || (b->f[idx] & BAKE_F_SKIP));
        for(i=0; i<(s32)o->mesh.childNum && depth<64; i++) {
            if(!BakePruneWalk(b, o->mesh.child[i], depth+1)) {
                all = FALSE;
            }
        }
    }
    if(all) {
        b->f[idx] |= BAKE_F_PRUNE;
    }
    return all;
}

/* the model's root, or NULL once it is killed (Hu3DBakeKill clears b->hsf): the walks then stop instead of reading a freed model */
static HSFOBJECT *BakeRoot(BAKEMODEL *b)
{
    if(!b->hsf) {
        static s32 once;
        if(!once) { /* a walk reached a killed model: report it once (log.txt on the Vita), then stop the bake for it */
            once = 1;
            fprintf(stderr, "[bake] walk on a killed model (state %d, model %d): stopped\n", (int)b->state, (int)(b->modelP ? b->modelP - Hu3DData : -1));
        }
        return NULL;
    }
    return b->hsf->root;
}

static void BakeFlags(BAKEMODEL *b)
{
    s32 i;
    HSFOBJECT *root = BakeRoot(b);
    if(!root) {
        b->state = BAKE_ST_DEAD;
        return;
    }
    memset(b->f, 0, b->objNum);
    bakeScanN = 0;
    b->full = 0;
    BakeScan(b, root, NULL, FALSE, -1, FALSE, 0);
    for(i=0; i<b->objNum; i++) {
        /* a node without parts (hidden, no faces) that stands still needs no drawing either */
        b->f[i] = (b->f[i] & 0xC0) ? 0 : BAKE_F_SKIP;
    }
    for(i=0; i<bakeScanN; i++) {
        BAKEPART *p = &b->part[i];
        if(p->dyn || (!p->hid && (!p->cls || (b->state == BAKE_ST_BUILD && p->cls >= b->clsCur)))) {
            b->f[p->unit] &= ~BAKE_F_SKIP;
        }
    }
    for(i=0; i<b->objNum; i++) {
        if(b->dyn[i]) {
            b->f[i] &= ~BAKE_F_SKIP;
        }
    }
    BakePruneWalk(b, root, 0);
}

static BOOL BakeAttrEq(const HSFATTRIBUTE *a, const HSFATTRIBUTE *b)
{
    return a == b || (a->animWorkP == b->animWorkP && a->bitmap == b->bitmap && a->kColor == b->kColor && a->unk20 == b->unk20
        && a->unk8[2] == b->unk8[2] && a->nbtTpLvl == b->nbtTpLvl && a->scale.x == b->scale.x && a->scale.y == b->scale.y
        && a->trans.x == b->trans.x && a->trans.y == b->trans.y && a->wrapS == b->wrapS && a->wrapT == b->wrapT
        && a->maxLod == b->maxLod && a->flag == b->flag);
}

static BOOL BakeMatEq(const HSFMATERIAL *a, const HSFATTRIBUTE *aa, const HSFMATERIAL *b, const HSFATTRIBUTE *ba)
{
    s32 i;
    if(a == b && aa == ba) {
        return TRUE;
    }
    if(a->pass != b->pass || a->vtxMode != b->vtxMode || memcmp(a->litColor, b->litColor, 6) != 0 || a->hiliteScale != b->hiliteScale
        || a->invAlpha != b->invAlpha || a->refAlpha != b->refAlpha || a->flags != b->flags || a->attrNum != b->attrNum) {
        return FALSE;
    }
    for(i=0; i<(s32)a->attrNum; i++) {
        if(!BakeAttrEq(&aa[a->attr[i]], &ba[b->attr[i]])) {
            return FALSE;
        }
    }
    return TRUE;
}

/* may two parts be one mesh? (their materials may change later: the pairs are compared at every draw) */
static BOOL BakeSame(BAKEMODEL *b, const BAKEPART *p, const BAKEPART *q)
{
    HSFCONSTDATA *pc = p->obj->constData, *qc = q->obj->constData;
    HSFMATERIAL *pm = &p->obj->mesh.material[p->mat], *qm = &q->obj->mesh.material[q->mat];
    if(p->obj->flags != q->obj->flags || ((pc->attr ^ qc->attr) & BAKE_CONST_WATCH & ~(u32)HU3D_CONST_SHADOW)
        || pc->hiliteMap != qc->hiliteMap || p->obj->mesh.matPass != q->obj->mesh.matPass) {
        return FALSE;
    }
    if(pm != qm && (b->matOwn[p->mat] || b->matOwn[q->mat])) {
        return FALSE;
    }
    return BakeMatEq(pm, p->obj->mesh.attribute, qm, q->obj->mesh.attribute);
}

/* is the 3x3 part a rotation times one factor? returns the factor, 0 if not */
static double BakeUniform(const double m[3][4])
{
    double r0 = m[0][0]*m[0][0] + m[0][1]*m[0][1] + m[0][2]*m[0][2];
    double r1 = m[1][0]*m[1][0] + m[1][1]*m[1][1] + m[1][2]*m[1][2];
    double r2 = m[2][0]*m[2][0] + m[2][1]*m[2][1] + m[2][2]*m[2][2];
    double a = m[0][0]*m[1][0] + m[0][1]*m[1][1] + m[0][2]*m[1][2];
    double c = m[0][0]*m[2][0] + m[0][1]*m[2][1] + m[0][2]*m[2][2];
    double d = m[1][0]*m[2][0] + m[1][1]*m[2][1] + m[1][2]*m[2][2];
    double t = r0*1e-4;
    if(r0 < 1e-12 || fabs(r1-r0) > t || fabs(r2-r0) > t || fabs(a) > t || fabs(c) > t || fabs(d) > t) {
        return 0.0;
    }
    return sqrt(r0);
}

/* ---- making a batch ---- */
typedef struct { u32 *stamp; u16 *val; s32 max; u32 cur; u16 num; } BAKEMAP;
static u32 bakeStamp;
static u16 BakeMapGet(BAKEMAP *m, s32 i, BOOL *newF)
{
    if(m->stamp[i] == bakeStamp) {
        *newF = FALSE;
        return m->val[i];
    }
    m->stamp[i] = bakeStamp;
    *newF = TRUE;
    return m->val[i] = m->num++;
}

static s32 BakeFaceIdx(const HSFFACE *face, HSFFACEINDEX out[3], s32 n)
{
    /* triangle n of the face, corners in the order MDFaceDraw's lists give the GX */
    static const u8 quad[2][3] = { { 0, 2, 3 }, { 0, 3, 1 } };
    switch(face->type & 7) {
        case 2:
            if(n > 0) return 0;
            out[0] = face->index[0]; out[1] = face->index[2]; out[2] = face->index[1];
            return 1;
        case 3:
            if(n > 1) return 0;
            out[0] = face->index[quad[n][0]]; out[1] = face->index[quad[n][1]]; out[2] = face->index[quad[n][2]];
            return 1;
        case 4: {
            HSFFACEINDEX v[3];
            s32 i;
            if(n > (s32)face->strip.count) return 0;
            for(i=0; i<3; i++) {
                s32 k = n + i;
                v[i] = k == 0 ? face->index[0] : k == 1 ? face->index[2] : k == 2 ? face->index[1] : face->strip.data[k-3];
            }
            if(n & 1) {
                out[0] = v[1]; out[1] = v[0]; out[2] = v[2];
            } else {
                out[0] = v[0]; out[1] = v[1]; out[2] = v[2];
            }
            return 1;
        }
    }
    return 0;
}

static inline u8 *BakePut16(u8 *d, u32 v)
{
    d[0] = (u8)(v >> 8);
    d[1] = (u8)v;
    return d + 2;
}

/* another number for every batch or rig made: hsfdirect.inc sees that a record was used again */
static u8 BakeSerial(void)
{
    static u8 serial;
    return ++serial ? serial : ++serial;
}

static BOOL BakeBuild(BAKEMODEL *b, const BAKEITEM *list, s32 num)
{
    BAKEPART *first = &b->part[list[0].part];
    HSFOBJECT *ro = first->obj;
    HSFMATERIAL *matP = &ro->mesh.material[first->mat];
    BOOL stF = matP->attrNum != 0, clrF = matP->vtxMode == 5, newF;
    BAKEMAP map[4];
    BAKEBATCH *t = NULL;
    u32 tris = 0, size, dlSize;
    s32 i, j, k, n, slot, last, parts = 0;
    HuVecF *pos, *nrm, lo = { 1e30f, 1e30f, 1e30f }, hi = { -1e30f, -1e30f, -1e30f };
    HuVec2f *st;
    GXColor *clr;
    u8 *mem, *dl, *d;
    BOOL ret = FALSE;

    memset(map, 0, sizeof map);
    for(i=0; i<num; i++) {
        HSFMESH *m = &b->part[list[i].part].obj->mesh;
        tris += list[i].tris;
        if(i && list[i].part == list[i-1].part) {
            continue;
        }
        parts++;
        if(m->vertex->count > map[0].max) map[0].max = m->vertex->count;
        if(m->normal->count > map[1].max) map[1].max = m->normal->count;
        if(stF && m->st && m->st->count > map[2].max) map[2].max = m->st->count;
        if(clrF && m->color && m->color->count > map[3].max) map[3].max = m->color->count;
    }
    if(tris == 0 || tris > 21000) {
        return FALSE;
    }
    for(k=0; k<4; k++) {
        map[k].stamp = calloc(map[k].max + 1, sizeof(u32));
        map[k].val = malloc((map[k].max + 1)*sizeof(u16));
        if(!map[k].stamp || !map[k].val) {
            goto done;
        }
    }
    /* count first: how many different values each array gets */
    bakeStamp = 0;
    for(i=0, last=-1; i<num; i++) {
        const HSFFACE *face = (const HSFFACE *)b->part[list[i].part].obj->mesh.face->data + list[i].face;
        HSFFACEINDEX v[3];
        if(list[i].part != last) {
            last = list[i].part;
            bakeStamp++;
        }
        for(n=0; BakeFaceIdx(face, v, n); n++) {
            for(k=0; k<3; k++) {
                if((u16)v[k].vertex >= (u32)map[0].max || (u16)v[k].normal >= (u32)map[1].max || (stF && (u16)v[k].st >= (u32)map[2].max)
                    || (clrF && (u16)v[k].color >= (u32)map[3].max)) {
                    goto done; /* an index outside its array: leave this one to the old path */
                }
                BakeMapGet(&map[0], (u16)v[k].vertex, &newF);
                BakeMapGet(&map[1], (u16)v[k].normal, &newF);
                if(stF) BakeMapGet(&map[2], (u16)v[k].st, &newF);
                if(clrF) BakeMapGet(&map[3], (u16)v[k].color, &newF);
            }
        }
    }
    dlSize = (3 + tris*3*(4 + (stF ? 2 : 0) + (clrF ? 2 : 0)) + 31) & ~31u;
    size = ((map[0].num*sizeof(HuVecF) + 31) & ~31u) + ((map[1].num*sizeof(HuVecF) + 31) & ~31u) + ((map[2].num*sizeof(HuVec2f) + 31) & ~31u)
        + ((map[3].num*sizeof(GXColor) + 31) & ~31u) + dlSize;
    mem = BakeAlloc(size);
    if(!mem) {
        PortOptOff("part of the static bake", "its pool is full");
        if(bakeLog) fprintf(stderr, "[bake] pool full (%u bytes asked)\n", size);
        goto done;
    }
    pos = (HuVecF *)mem;
    nrm = (HuVecF *)((u8 *)pos + ((map[0].num*sizeof(HuVecF) + 31) & ~31u));
    st = (HuVec2f *)((u8 *)nrm + ((map[1].num*sizeof(HuVecF) + 31) & ~31u));
    clr = (GXColor *)((u8 *)st + ((map[2].num*sizeof(HuVec2f) + 31) & ~31u));
    dl = (u8 *)clr + ((map[3].num*sizeof(GXColor) + 31) & ~31u);
    d = dl;
    *d++ = 0x90; /* GX_TRIANGLES | GX_VTXFMT0 */
    d = BakePut16(d, tris*3);
    for(k=0; k<4; k++) {
        map[k].num = 0;
    }
    memset(map[0].stamp, 0, map[0].max*sizeof(u32));
    memset(map[1].stamp, 0, map[1].max*sizeof(u32));
    memset(map[2].stamp, 0, map[2].max*sizeof(u32));
    memset(map[3].stamp, 0, map[3].max*sizeof(u32));
    bakeStamp = 0;
    for(i=0; i<num; i=last) {
        BAKEPART *p = &b->part[list[i].part];
        HSFMESH *m = &p->obj->mesh;
        HSFFACE *face = m->face->data;
        const HuVecF *sp = m->vertex->data;
        const HSFS8VEC *sn = m->normal->data;
        const HuVec2f *ss = stF ? m->st->data : NULL;
        const GXColor *sc = clrF ? m->color->data : NULL;
        double s = BakeUniform(p->m), nm[3][3], len;
        const double (*q)[4] = (const double (*)[4])p->m;
        if(s != 0.0) {
            for(j=0; j<3; j++) for(k=0; k<3; k++) nm[j][k] = q[j][k]/s;
        } else {
            /* cofactors: the inverse transpose times the determinant */
            nm[0][0] = q[1][1]*q[2][2]-q[1][2]*q[2][1]; nm[0][1] = q[1][2]*q[2][0]-q[1][0]*q[2][2]; nm[0][2] = q[1][0]*q[2][1]-q[1][1]*q[2][0];
            nm[1][0] = q[2][1]*q[0][2]-q[2][2]*q[0][1]; nm[1][1] = q[2][2]*q[0][0]-q[2][0]*q[0][2]; nm[1][2] = q[2][0]*q[0][1]-q[2][1]*q[0][0];
            nm[2][0] = q[0][1]*q[1][2]-q[0][2]*q[1][1]; nm[2][1] = q[0][2]*q[1][0]-q[0][0]*q[1][2]; nm[2][2] = q[0][0]*q[1][1]-q[0][1]*q[1][0];
            if(q[0][0]*nm[0][0] + q[0][1]*nm[0][1] + q[0][2]*nm[0][2] < 0.0) {
                for(j=0; j<3; j++) for(k=0; k<3; k++) nm[j][k] = -nm[j][k];
            }
        }
        bakeStamp++;
        for(last=i; last<num && list[last].part == list[i].part; last++) {
            HSFFACEINDEX v[3];
            for(n=0; BakeFaceIdx(&face[list[last].face], v, n); n++) {
                for(k=0; k<3; k++) {
                    u16 x;
                    x = BakeMapGet(&map[0], (u16)v[k].vertex, &newF);
                    if(newF) {
                        const HuVecF *a = &sp[(u16)v[k].vertex];
                        HuVecF *o = &pos[x];
                        o->x = q[0][0]*a->x + q[0][1]*a->y + q[0][2]*a->z + q[0][3];
                        o->y = q[1][0]*a->x + q[1][1]*a->y + q[1][2]*a->z + q[1][3];
                        o->z = q[2][0]*a->x + q[2][1]*a->y + q[2][2]*a->z + q[2][3];
                        if(o->x < lo.x) lo.x = o->x;
                        if(o->x > hi.x) hi.x = o->x;
                        if(o->y < lo.y) lo.y = o->y;
                        if(o->y > hi.y) hi.y = o->y;
                        if(o->z < lo.z) lo.z = o->z;
                        if(o->z > hi.z) hi.z = o->z;
                    }
                    d = BakePut16(d, x);
                    x = BakeMapGet(&map[1], (u16)v[k].normal, &newF);
                    if(newF) {
                        const HSFS8VEC *a = &sn[(u16)v[k].normal];
                        double ax = a->x/64.0, ay = a->y/64.0, az = a->z/64.0;
                        double nx = nm[0][0]*ax + nm[0][1]*ay + nm[0][2]*az;
                        double ny = nm[1][0]*ax + nm[1][1]*ay + nm[1][2]*az;
                        double nz = nm[2][0]*ax + nm[2][1]*ay + nm[2][2]*az;
                        if(s == 0.0) {
                            len = sqrt(nx*nx + ny*ny + nz*nz);
                            len = len > 0.0 ? sqrt(ax*ax + ay*ay + az*az)/len : 0.0;
                            nx *= len; ny *= len; nz *= len;
                        }
                        nrm[x].x = nx; nrm[x].y = ny; nrm[x].z = nz;
                    }
                    d = BakePut16(d, x);
                    if(clrF) {
                        x = BakeMapGet(&map[3], (u16)v[k].color, &newF);
                        if(newF) clr[x] = sc[(u16)v[k].color];
                        d = BakePut16(d, x);
                    }
                    if(stF) {
                        x = BakeMapGet(&map[2], (u16)v[k].st, &newF);
                        if(newF) st[x] = ss[(u16)v[k].st];
                        d = BakePut16(d, x);
                    }
                }
            }
        }
    }
    while(d < dl + dlSize) {
        *d++ = 0;
    }
    DCStoreRange(mem, size);
    /* a free slot, or a new one */
    for(slot=0; slot<b->batchNum; slot++) {
        if(!b->batch[slot]->used) {
            break;
        }
    }
    if(slot == b->batchNum) {
        if(b->batchNum == b->batchMax) {
            s32 max = b->batchMax ? b->batchMax*2 : 64;
            BAKEBATCH **nb = realloc(b->batch, max*sizeof *nb);
            if(!nb) {
                BakeFree(mem);
                goto done;
            }
            b->batch = nb;
            b->batchMax = max;
        }
        b->batch[b->batchNum] = calloc(1, sizeof(BAKEBATCH));
        if(!b->batch[b->batchNum]) {
            BakeFree(mem);
            goto done;
        }
        b->batchNum++;
    }
    t = b->batch[slot];
    memset(t, 0, sizeof *t);
    t->part = malloc(parts*sizeof(u16));
    t->pair = malloc(parts*sizeof(BAKEPAIR));
    if(!t->part || !t->pair) {
        free(t->part);
        free(t->pair);
        t->part = NULL;
        t->pair = NULL;
        BakeFree(mem);
        goto done;
    }
    t->mem = mem;
    t->used = 1; /* ok when its class is whole */
    t->cls = first->cls;
    t->first = 0xFFFF;
    t->tris = tris;
    for(i=0; i<num; i++) {
        BAKEPART *p = &b->part[list[i].part];
        HSFMATERIAL *pm = &p->obj->mesh.material[p->mat];
        if(i && list[i].part == list[i-1].part) {
            continue;
        }
        t->part[t->partNum++] = list[i].part;
        if(list[i].part < t->first) t->first = list[i].part;
        t->alpha |= p->alpha;
        if(pm != matP || p->obj->mesh.attribute != ro->mesh.attribute) {
            for(j=0; j<t->pairNum; j++) {
                if(t->pair[j].mat == pm && t->pair[j].attr == p->obj->mesh.attribute) {
                    break;
                }
            }
            if(j == t->pairNum) {
                t->pair[j].mat = pm;
                t->pair[j].rep = matP;
                t->pair[j].attr = p->obj->mesh.attribute;
                t->pair[j].repAttr = ro->mesh.attribute;
                t->pairNum++;
            }
        }
    }
    t->c.x = (lo.x + hi.x)*0.5f; t->c.y = (lo.y + hi.y)*0.5f; t->c.z = (lo.z + hi.z)*0.5f;
    t->h.x = (hi.x - lo.x)*0.5f; t->h.y = (hi.y - lo.y)*0.5f; t->h.z = (hi.z - lo.z)*0.5f;
    t->face[0].type = 2;
    t->face[0].mat = first->mat;
    t->dd.dlOfs = 0;
    t->dd.dlSize = dlSize;
    t->dd.polyCnt = 1;
    t->cd = *(HSFCONSTDATA *)ro->constData;
    t->cd.drawData = &t->dd;
    t->cd.dlBuf = dl;
    t->cd.triCnt = tris;
    t->cd.bakeF = BakeSerial();
    t->cd.e2BoundsOk = 0;
    t->cd.e2RunOk = 0;
    t->cd.e2RunNum = 1;
    t->cd.e2RunBox = NULL;
    t->cd.skin = NULL;
    t->cd.lod = NULL;
    t->obj.name = "bake";
    t->obj.type = HSF_OBJ_MESH;
    t->obj.constData = &t->cd;
    t->obj.flags = ro->flags;
    t->obj.mesh = ro->mesh;
    t->obj.mesh.childNum = 0;
    t->buf[0].count = 1;          t->buf[0].data = t->face; t->obj.mesh.face = &t->buf[0];
    t->buf[1].count = map[0].num; t->buf[1].data = pos;     t->obj.mesh.vertex = &t->buf[1];
    t->buf[2].count = map[1].num; t->buf[2].data = nrm;     t->obj.mesh.normal = &t->buf[2];
    t->buf[3].count = map[2].num; t->buf[3].data = st;      t->obj.mesh.st = &t->buf[3];
    t->buf[4].count = map[3].num; t->buf[4].data = clr;     t->obj.mesh.color = clrF ? &t->buf[4] : NULL;
    ret = TRUE;
done:
    for(k=0; k<4; k++) {
        free(map[k].stamp);
        free(map[k].val);
    }
    return ret;
}

/* ---- planning: which parts go together ---- */
static s32 bakeSortAxis;
static int BakeCmpPart(const void *x, const void *y)
{
    const BAKEITEM *p = x, *q = y;
    if(p->part != q->part) return p->part < q->part ? -1 : 1;
    return p->face < q->face ? -1 : p->face > q->face;
}
static int BakeCmpAxis(const void *x, const void *y)
{
    float a = (&((const BAKEITEM *)x)->c.x)[bakeSortAxis], c = (&((const BAKEITEM *)y)->c.x)[bakeSortAxis];
    if(a != c) return a < c ? -1 : 1;
    return BakeCmpPart(x, y);
}

static void BakeSplit(BAKEMODEL *b, BAKEITEM *list, s32 num, float size)
{
    u32 tris = 0, half = 0;
    HuVecF lo = { 1e30f, 1e30f, 1e30f }, hi = { -1e30f, -1e30f, -1e30f };
    s32 i, axis;
    float ext[3];
    for(i=0; i<num; i++) {
        BAKEITEM *p = &list[i];
        tris += p->tris;
        if(p->c.x < lo.x) lo.x = p->c.x;
        if(p->c.y < lo.y) lo.y = p->c.y;
        if(p->c.z < lo.z) lo.z = p->c.z;
        if(p->c.x > hi.x) hi.x = p->c.x;
        if(p->c.y > hi.y) hi.y = p->c.y;
        if(p->c.z > hi.z) hi.z = p->c.z;
    }
    ext[0] = hi.x-lo.x; ext[1] = hi.y-lo.y; ext[2] = hi.z-lo.z;
    axis = ext[0] >= ext[1] ? (ext[0] >= ext[2] ? 0 : 2) : (ext[1] >= ext[2] ? 1 : 2);
    if(num == 1 || tris <= (u32)bakeCellTris || (tris <= (u32)bakeCellTris*4 && ext[axis] < size*0.2f)) {
        qsort(list, num, sizeof(BAKEITEM), BakeCmpPart); /* the faces of a part in the file's order: strips stay strips for the vertex cache */
        b->jobEnd[b->jobNum] = (b->jobNum ? b->jobEnd[b->jobNum-1] : 0) + num;
        b->jobNum++;
        return;
    }
    bakeSortAxis = axis;
    qsort(list, num, sizeof(BAKEITEM), BakeCmpAxis);
    for(i=0; i<num-1; i++) {
        half += list[i].tris;
        if(half*2 >= tris) {
            i++;
            break;
        }
    }
    if(i >= num) i = num-1;
    BakeSplit(b, list, i, size);
    BakeSplit(b, list+i, num-i, size);
}

static void BakeRange(BAKEMODEL *b, const HSFBUFFER *buf, u32 size)
{
    const u8 *lo, *hi;
    if(!buf || !buf->data) {
        return;
    }
    lo = buf->data;
    hi = lo + buf->count*size;
    if(!b->lo || lo < b->lo) b->lo = lo;
    if(hi > b->hi) b->hi = hi;
}

static void BakePlan(BAKEMODEL *b)
{
    static const BAKEMTX ident = { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } };
    s32 i, k, n, num = 0, cls = 0, units = 0, items = 0, itemMax, *rng;
    HuVecF lo = { 1e30f, 1e30f, 1e30f }, hi = { -1e30f, -1e30f, -1e30f };
    float size;
    s32 *rep;

    HSFOBJECT *root = BakeRoot(b);
    if(!root) {
        b->state = BAKE_ST_DEAD;
        return;
    }
    b->jobNum = b->jobCur = 0;
    bakeScanN = 0;
    bakeScanFail = FALSE;
    b->full = 1;
    memset(b->f, 0, b->objNum);
    BakeScan(b, root, &ident, FALSE, -1, FALSE, 0);
    b->full = 0;
    if(bakeScanFail) {
        b->state = BAKE_ST_DEAD;
        return;
    }
    BakeJobsEnd(b);
    b->clsFirst = b->clsCur = b->clsNext;
    rep = malloc((bakeScanN+1)*sizeof(s32));
    if(!rep) {
        b->state = BAKE_ST_DEAD;
        return;
    }
    for(i=0; i<bakeScanN; i++) {
        BAKEPART *p = &b->part[i];
        u32 a;
        if(p->dyn || p->hid || p->cls) {
            continue;
        }
        /* highlights and reflections look the normal up as it is: only turned, never stretched */
        a = ((HSFCONSTDATA *)p->obj->constData)->attr;
        if((a & (HU3D_CONST_HILITE|HU3D_CONST_REFLECT)) || (b->modelP->attr & HU3D_ATTR_HILITE)) {
            if(BakeUniform(p->m) == 0.0) {
                continue;
            }
        }
        for(k=0; k<cls; k++) {
            if(b->part[rep[k]].key == p->key && b->part[rep[k]].alpha == p->alpha && BakeSame(b, &b->part[rep[k]], p)) {
                break;
            }
        }
        if(k == cls) {
            rep[cls++] = i;
        }
        p->cls = b->clsFirst + k;
        num++;
        for(n=0; n<p->obj->mesh.face->count; n++) {
            items += (((HSFFACE *)p->obj->mesh.face->data)[n].mat & 0xFFF) == p->mat;
        }
        BakeRange(b, p->obj->mesh.vertex, sizeof(HuVecF));
        BakeRange(b, p->obj->mesh.normal, sizeof(HSFS8VEC));
        BakeRange(b, p->obj->mesh.st, sizeof(HuVec2f));
        BakeRange(b, p->obj->mesh.color, sizeof(GXColor));
    }
    free(rep);
    b->clsNext = b->clsFirst + cls;
    itemMax = items;
    b->jobEnd = malloc((items+1)*sizeof(s32));
    b->item = malloc((items+1)*sizeof(BAKEITEM));
    if(!b->jobEnd || !b->item) {
        b->state = BAKE_ST_DEAD;
        return;
    }
    rng = malloc((cls+1)*sizeof(s32));
    if(!rng) {
        b->state = BAKE_ST_DEAD;
        return;
    }
    for(k=0, items=0; k<cls; k++) {
        s32 from = items;
        for(i=0; i<bakeScanN; i++) {
            BAKEPART *p = &b->part[i];
            const HSFFACE *face;
            const HuVecF *v;
            if(p->dyn || p->hid || p->cls != b->clsFirst + k) {
                continue;
            }
            face = p->obj->mesh.face->data;
            for(n=0; n<p->obj->mesh.face->count && items<itemMax; n++, face++) {
                BAKEITEM *it = &b->item[items];
                float x, y, z;
                if((face->mat & 0xFFF) != p->mat || !(it->tris = BakeFaceTris(face))) {
                    continue;
                }
                v = (const HuVecF *)p->obj->mesh.vertex->data + (u16)face->index[1].vertex;
                x = v->x; y = v->y; z = v->z;
                if((face->type & 7) == 4 && face->strip.count > 2) { /* the middle of a strip */
                    v = (const HuVecF *)p->obj->mesh.vertex->data + (u16)face->strip.data[face->strip.count/2].vertex;
                    x = v->x; y = v->y; z = v->z;
                }
                it->c.x = p->m[0][0]*x + p->m[0][1]*y + p->m[0][2]*z + p->m[0][3];
                it->c.y = p->m[1][0]*x + p->m[1][1]*y + p->m[1][2]*z + p->m[1][3];
                it->c.z = p->m[2][0]*x + p->m[2][1]*y + p->m[2][2]*z + p->m[2][3];
                it->part = i;
                it->face = n;
                if(it->c.x < lo.x) lo.x = it->c.x;
                if(it->c.y < lo.y) lo.y = it->c.y;
                if(it->c.z < lo.z) lo.z = it->c.z;
                if(it->c.x > hi.x) hi.x = it->c.x;
                if(it->c.y > hi.y) hi.y = it->c.y;
                if(it->c.z > hi.z) hi.z = it->c.z;
                items++;
            }
        }
        rng[k] = from;
    }
    size = hi.x-lo.x;
    if(hi.y-lo.y > size) size = hi.y-lo.y;
    if(hi.z-lo.z > size) size = hi.z-lo.z;
    for(k=0; k<cls; k++) {
        n = (k+1 < cls ? rng[k+1] : items) - rng[k];
        if(n) {
            BakeSplit(b, b->item + rng[k], n, size);
        }
    }
    free(rng);
    for(i=0; i<b->objNum; i++) {
        units += b->object[i].type == HSF_OBJ_MESH || b->object[i].type == HSF_OBJ_REPLICA;
    }
    if(bakeLog) {
        s32 dynN = 0;
        for(i=0; i<bakeScanN; i++) dynN += b->part[i].dyn;
        fprintf(stderr, "[bake] step %u model %d (layer %d): %d nodes, %d meshes, %d parts, %d not bakeable, %d parts of %d materials -> %d batches\n",
            GlobalCounter, (int)(b->modelP - Hu3DData), b->modelP->layerNo, b->objNum, units, bakeScanN, dynN, num, cls, b->jobNum);
    }
    for(i=0; bakeLog > 1 && b->batchNum == 0 && num < 4 && i<bakeScanN; i++) {
        const BAKEPART *p = &b->part[i];
        fprintf(stderr, "[bake]   not baked: %s mat %d attr %X flags %X tris %u dyn %d moves %d\n", p->obj->name, p->mat,
            (unsigned)((HSFCONSTDATA *)p->obj->constData)->attr, (unsigned)p->obj->flags, (unsigned)p->tris, p->dyn, b->dyn[p->obj - b->object]);
    }
    if(b->batchNum == 0 && num < 4) {
        b->state = BAKE_ST_DEAD;
        return;
    }
    b->state = BAKE_ST_BUILD;
    b->builds++;
    BakeFlags(b); /* (the full scan used them) */
}

static int BakeCmpOrder(const void *x, const void *y)
{
    const BAKEBATCH *p = *(BAKEBATCH *const *)x, *q = *(BAKEBATCH *const *)y;
    if(p->used != q->used) return p->used ? -1 : 1;
    if(p->alpha != q->alpha) return p->alpha < q->alpha ? -1 : 1;
    if(p->cls != q->cls) return p->cls < q->cls ? -1 : 1; /* cells of one material in a row: its state is sent once */
    if(p->first != q->first) return p->first < q->first ? -1 : 1;
    return 0;
}

static void BakeBuildSome(BAKEMODEL *b)
{
    s32 budget = BAKE_STEP_TRIS, i;
    while(b->jobCur < b->jobNum && budget > 0) {
        s32 from = b->jobCur ? b->jobEnd[b->jobCur-1] : 0, to = b->jobEnd[b->jobCur];
        s32 cls = b->part[b->item[from].part].cls;
        for(i=from; i<to; i++) {
            budget -= b->item[i].tris;
        }
        if(cls) {
            b->clsCur = cls;
            if(!BakeBuild(b, b->item+from, to-from)) {
                BakeClassDrop(b, cls); /* all of a material or nothing */
            }
        }
        b->jobCur++;
    }
    /* what is whole is drawn from now on (its lists are decoded when first drawn: some every picture, never all at once) */
    b->clsCur = b->jobCur == b->jobNum ? b->clsNext : b->part[b->item[b->jobEnd[b->jobCur-1]].part].cls;
    if(!b->clsCur) {
        b->clsCur = b->clsFirst; /* (a dropped class is next: show the new ones a step later) */
    }
    for(i=0; i<b->batchNum; i++) {
        b->batch[i]->ok = b->batch[i]->used && b->batch[i]->cls < b->clsCur;
    }
    qsort(b->batch, b->batchNum, sizeof *b->batch, BakeCmpOrder);
    if(b->jobCur < b->jobNum) {
        BakeFlags(b);
        return;
    }
    BakeJobsEnd(b);
    b->state = BAKE_ST_ON;
    BakeFlags(b);
    if(bakeLog) {
        u32 tris = 0, left = 0, alpha = 0, used = 0, pruned = 0;
        for(i=0; i<b->batchNum; i++) {
            if(b->batch[i]->used) {
                tris += b->batch[i]->tris;
                alpha += b->batch[i]->alpha;
                used++;
            }
        }
        for(i=0; i<bakeScanN; i++) left += !b->part[i].cls && !b->part[i].hid;
        for(i=0; i<b->objNum; i++) pruned += (b->f[i] & BAKE_F_PRUNE) != 0;
        fprintf(stderr, "[bake] step %u model %d: %u batches (%u cut-out), %u triangles, %u of %d parts left to the old path, %u of %d nodes pruned\n",
            (unsigned)GlobalCounter, (int)(b->modelP - Hu3DData), used, alpha, tris, left, (int)bakeScanN, pruned, (int)b->objNum);
        for(i=0; bakeLog > 1 && i<bakeScanN; i++) {
            BAKEPART *p = &b->part[i];
            if(!p->cls && !p->hid) {
                HSFCONSTDATA *cd = p->obj->constData;
                fprintf(stderr, "[bake]   left: %s mat %d attr %X flags %X tris %u dyn %d\n", p->obj->name, p->mat, (unsigned)cd->attr,
                    (unsigned)p->obj->flags, (unsigned)p->tris, p->dyn);
            }
        }
    }
}

/* ---- every draw ---- */
static BOOL BakeStart(BAKEMODEL *b, HU3DMODEL *modelP)
{
    HSFDATA *hsf = modelP->hsf;
    s32 i, meshNum = 0;
    b->modelP = modelP;
    b->hsf = hsf;
    b->object = hsf->object;
    b->objNum = hsf->objectNum;
    b->motF = modelP->motId != HU3D_MOTID_NONE;
    b->state = BAKE_ST_DEAD;
    b->clsNext = b->clsFirst = b->clsCur = 1; /* class 0 = none */
    if(hsf->cenvNum != 0 || b->objNum <= 0 || !hsf->root) {
        return FALSE;
    }
    for(i=0; i<b->objNum; i++) {
        meshNum += hsf->object[i].type == HSF_OBJ_MESH || hsf->object[i].type == HSF_OBJ_REPLICA;
    }
    if(meshNum < 4) {
        return FALSE;
    }
    b->f = calloc(b->objNum, 1);
    b->dyn = calloc(b->objNum, 1);
    b->matOwn = calloc(4096, 1);
    b->watch = malloc(b->objNum*sizeof(BAKEWATCH));
    if(!b->f || !b->dyn || !b->matOwn || !b->watch) {
        return FALSE;
    }
    for(i=0; i<b->objNum; i++) {
        HSFOBJECT *o = &hsf->object[i];
        BAKEWATCH *w = &b->watch[b->watchNum];
        if(o->type == HSF_OBJ_CAMERA || o->type == HSF_OBJ_LIGHT) {
            continue;
        }
        w->obj = o;
        w->idx = i;
        w->tr = b->motF ? &o->mesh.curr : &o->mesh.base;
        w->cd = o->type == HSF_OBJ_MESH ? o->constData : NULL;
        w->v = *w->tr;
        w->flags = o->flags;
        w->attr = w->cd ? w->cd->attr & BAKE_CONST_WATCH : 0;
        w->hook = w->cd ? w->cd->hookMdlId : HU3D_MODELID_NONE;
        b->watchNum++;
    }
    b->state = BAKE_ST_WATCH;
    return TRUE;
}

/* parts whose node moved leave their batches */
static void BakeBreak(BAKEMODEL *b)
{
    s32 i, n = 0;
    if(b->state == BAKE_ST_BUILD) {
        BakeJobsEnd(b); /* plan again: classes that are not whole go */
        for(i=b->clsCur; i<b->clsNext; i++) {
            BakeClassDrop(b, i);
        }
    }
    HSFOBJECT *root = BakeRoot(b);
    if(!root) {
        b->state = BAKE_ST_DEAD;
        return;
    }
    memset(b->f, 0, b->objNum);
    bakeScanN = 0;
    b->full = 0;
    BakeScan(b, root, NULL, FALSE, -1, FALSE, 0);
    for(i=0; i<bakeScanN; i++) {
        BAKEPART *p = &b->part[i];
        if(p->dyn && p->cls) {
            BakeClassDrop(b, p->cls);
            n++;
        }
    }
    BakeFlags(b);
    b->state = BAKE_ST_WATCH;
    b->still = 0;
    Hu3DBakeStats[3]++;
    if(bakeLog && n) {
        fprintf(stderr, "[bake] step %u model %d: %d materials broken\n", GlobalCounter, (int)(b->modelP - Hu3DData), n);
    }
}

static BOOL BakeHit(const HSFBUFFER *buf, u32 size, const u8 *lo, const u8 *hi)
{
    const u8 *p = buf ? buf->data : NULL;
    return p && lo < p + buf->count*size && hi > p;
}

static void BakeVerify(BAKEMODEL *b)
{
    s32 i, j, keep, changed = 0;
    BAKEWATCH *w = b->watch;

    for(i=keep=0; i<b->watchNum; i++, w++) {
        BOOL same;
#if defined(__GNUC__)
        __builtin_prefetch((const u8 *)w[4 < b->watchNum-i ? 4 : 0].tr);
#endif
        same = memcmp(&w->v, w->tr, sizeof(HSFTRANSFORM)) == 0 && w->flags == w->obj->flags
            && (!w->cd || ((w->cd->attr & BAKE_CONST_WATCH) == w->attr && w->cd->hookMdlId == w->hook));
        if(!same) {
            if(bakeLog > 1) {
                fprintf(stderr, "[bake] step %u model %d: %s moves (type %u)\n", GlobalCounter, (int)(b->modelP - Hu3DData), w->obj->name, w->obj->type);
            }
            b->dyn[w->idx] = 1;
            changed++;
            continue; /* off the list */
        }
        if(changed) {
            b->watch[keep] = *w;
        }
        keep++;
    }
    b->watchNum = keep;
    if(bakeBreakTest && b->state != BAKE_ST_WATCH && b->batchNum && GlobalCounter % bakeBreakTest == 0) {
        for(i=0; i<b->partNum; i++) { /* test: as if the first baked mesh had begun to move */
            if(b->part[i].cls && !b->part[i].dyn) {
                b->dyn[b->part[i].obj - b->object] = 1;
                changed++;
                break;
            }
        }
    }
    if(b->written) {
        u32 n = b->written;
        for(i=0; i<b->objNum; i++) {
            HSFOBJECT *o = &b->object[i];
            HSFMESH *m = &o->mesh;
            if(o->type != HSF_OBJ_MESH || b->dyn[i]) {
                continue;
            }
            for(j=0; j<(s32)(n < 4 ? n : 4); j++) {
                const u8 *lo = n > 4 ? b->lo : b->wLo[j], *hi = n > 4 ? b->hi : b->wHi[j];
                if(BakeHit(m->vertex, sizeof(HuVecF), lo, hi) || BakeHit(m->normal, sizeof(HSFS8VEC), lo, hi)
                    || BakeHit(m->st, sizeof(HuVec2f), lo, hi) || BakeHit(m->color, sizeof(GXColor), lo, hi)) {
                    b->dyn[i] = 1;
                    changed++;
                    if(bakeLog > 1) {
                        fprintf(stderr, "[bake] step %u model %d: %s rewritten\n", GlobalCounter, (int)(b->modelP - Hu3DData), o->name);
                    }
                    break;
                }
            }
        }
        b->written = 0;
    }
    for(i=0; i<b->batchNum; i++) {
        BAKEBATCH *t = b->batch[i];
        BOOL bad = FALSE;
        if(!t->used) {
            continue;
        }
        for(j=0; j<t->pairNum; j++) {
            BAKEPAIR *p = &t->pair[j];
            if(!BakeMatEq(p->mat, p->attr, p->rep, p->repAttr)) {
                s32 m = p->mat - b->part[t->part[0]].obj->mesh.material;
                if(m >= 0 && m < 4096) {
                    b->matOwn[m] = 1;
                }
                bad = TRUE;
            }
        }
        if(bad) {
            if(bakeLog > 1) {
                fprintf(stderr, "[bake] step %u model %d: a material of batch %d changed\n", GlobalCounter, (int)(b->modelP - Hu3DData), i);
            }
            BakeClassDrop(b, t->cls);
            changed++;
        }
    }
    if(changed) {
        BakeBreak(b);
    } else {
        b->still++;
    }
}

/* Camera pass of Hu3DExec: TRUE = the model's batches are drawn, its walk leaves their meshes out (bakeCur). */
static BOOL BakeBegin(HU3DMODEL *modelP)
{
    s32 id = modelP - Hu3DData;
    BAKEMODEL *b;

    if(bakeOn <= 0) {
        if(bakeOn == 0) {
            return FALSE;
        } else {
            const char *e = getenv("MP5_STATIC_BAKE");
            bakeOn = (e && *e == '0') ? 0 : 1;
            e = MP5_TEST_ENV("MP5_STATIC_BAKE_LOG");
            bakeLog = (e && *e) ? atoi(e) : 0;
            e = MP5_TEST_ENV("MP5_STATIC_BAKE_TRIS");
            if(e && *e) {
                bakeCellTris = atoi(e);
            }
            e = MP5_TEST_ENV("MP5_STATIC_BAKE_BREAK");
            if(e && *e) {
                bakeBreakTest = atoi(e);
            }
            if(!bakeOn) {
                return FALSE;
            }
        }
    }
    if(modelP->attr & BAKE_MODEL_NO) {
        return FALSE;
    }
    b = bakeTbl[id];
    if(!b) {
        b = calloc(1, sizeof *b);
        if(!b) {
            return FALSE;
        }
        BakeStart(b, modelP);
        bakeTbl[id] = b;
        bakeAll[bakeAllNum] = b;
        __atomic_store_n(&bakeAllNum, bakeAllNum+1, __ATOMIC_RELEASE);
        return FALSE;
    }
    if(b->hsf != modelP->hsf || (b->state != BAKE_ST_DEAD && b->motF != (modelP->motId != HU3D_MOTID_NONE))) {
        BakeReset(b);
        BakeStart(b, modelP);
        return FALSE;
    }
    if(b->state == BAKE_ST_DEAD) {
        return FALSE;
    }
    BakeVerify(b);
    if(b->state == BAKE_ST_WATCH) {
        if(b->still >= BAKE_SETTLE && b->builds < BAKE_BUILDS_MAX && !gPortDrawForced) {
            BakePlan(b);
        }
    } else if(b->state == BAKE_ST_BUILD) {
        BakeBuildSome(b);
    }
    return b->state != BAKE_ST_DEAD && b->batchNum != 0;
}

static BOOL BakeInView(const BAKEBATCH *t, Mtx m)
{
    float x, y, d, ex, ey, ed;
    x = m[0][0]*t->c.x + m[0][1]*t->c.y + m[0][2]*t->c.z + m[0][3];
    y = m[1][0]*t->c.x + m[1][1]*t->c.y + m[1][2]*t->c.z + m[1][3];
    d = -(m[2][0]*t->c.x + m[2][1]*t->c.y + m[2][2]*t->c.z + m[2][3]);
    ed = fabsf(m[2][0])*t->h.x + fabsf(m[2][1])*t->h.y + fabsf(m[2][2])*t->h.z;
    if(d + ed < e2OffNear || d - ed > e2OffFar) {
        return FALSE;
    }
    /* the box's reach along each side plane's normal */
#define BAKE_R(s, r, T) (fabsf(s m[r][0] + T*m[2][0])*t->h.x + fabsf(s m[r][1] + T*m[2][1])*t->h.y + fabsf(s m[r][2] + T*m[2][2])*t->h.z)
    ex = x - e2OffTw*d;
    if(ex > BAKE_R(+, 0, e2OffTw)) return FALSE;
    ex = -x - e2OffTw*d;
    if(ex > BAKE_R(-, 0, e2OffTw)) return FALSE;
    ey = y - e2OffTh*d;
    if(ey > BAKE_R(+, 1, e2OffTh)) return FALSE;
    ey = -y - e2OffTh*d;
    if(ey > BAKE_R(-, 1, e2OffTh)) return FALSE;
#undef BAKE_R
    return TRUE;
}

static void BakeDraw(BAKEMODEL *b, HU3DMODEL *modelP, Mtx mtx, HuVecF *scale, s32 alpha)
{
    static HU3DDRAWOBJ drawObj;
    s32 i;
    drawObj.model = modelP;
    drawObj.scale = *scale;
    PSMTXCopy(mtx, drawObj.matrix);
    for(i=0; i<b->batchNum; i++) {
        BAKEBATCH *t = b->batch[i];
        if(!t->ok || t->alpha != alpha) {
            continue;
        }
        if(!BakeInView(t, mtx)) {
            Hu3DBakeStats[1]++;
            continue;
        }
        t->cd.hiliteMap = ((HSFCONSTDATA *)b->part[t->part[0]].obj->constData)->hiliteMap;
        drawObj.object = &t->obj;
        ObjDraw(&drawObj);
        Hu3DBakeStats[0]++;
    }
}

/* nothing below this node is left to draw */
static BOOL BakeSkips(HSFOBJECT *objPtr)
{
    return bakeCur && hookIdx == HU3D_MODELID_NONE && (bakeCur->f[objPtr - bakeCur->object] & BAKE_F_PRUNE);
}

/* this mesh is in the batches (its children may not be) */
static BOOL BakeHas(HSFOBJECT *objPtr)
{
    return bakeCur && hookIdx == HU3D_MODELID_NONE && (bakeCur->f[objPtr - bakeCur->object] & BAKE_F_SKIP);
}

static void BakeModelDraw(HU3DMODEL *modelP, Mtx mtx, HuVecF *scale)
{
    BAKEMODEL *b = bakeTbl[modelP - Hu3DData];
    BakeDraw(b, modelP, mtx, scale, 0);
    bakeCur = b;
    objCall(modelP, modelP->hsf->root);
    bakeCur = NULL;
    BakeDraw(b, modelP, mtx, scale, 1);
}
