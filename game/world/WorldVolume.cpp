#include "world/WorldVolume.h"

#include "collision/CollisionContact.h"
#include "world/AnimatedVolume.h"
#include "collision/VolBox.h"
#include "collision/VolCapsule.h"
#include "collision/CDBObject.h"
#include "collision/Collision.h"
#include "collision/VolFiber.h"
#include "math/Line.h"
#include "collision/VolSphere.h"

// Functions are written in reverse address order: the game was compiled with
// deferred inlining, which emits them last to first.

#define BIG_FLOAT 3.4028235e38f

typedef dwi::list<const CCDBObject*>::node SubVolumeNode;

namespace {

// Farther apart than this along an axis, two volumes' boxes can't hold a hit.
// (A contact counts from CONTACT_EPSILON away; the rest is for rounding.)
const float kReach = 0.1f;

inline void GetBox(const IVolume& volume, CVector3& min, CVector3& max) { volume.GetExtents(min, max); }

inline void GetBox(const CLine3& line, CVector3& min, CVector3& max) {
    const CVector3& a = line.m_start;
    const CVector3& b = line.m_end;
    min.x = a.x < b.x ? a.x : b.x;
    min.y = a.y < b.y ? a.y : b.y;
    min.z = a.z < b.z ? a.z : b.z;
    max.x = a.x > b.x ? a.x : b.x;
    max.y = a.y > b.y ? a.y : b.y;
    max.z = a.z > b.z ? a.z : b.z;
}

// What a test that hits nothing leaves in the collision: a fiber asks for the
// nearest hit from then on (CCDBObject::TestCollision).
inline void Miss(const IVolume&, CCollision&) {}
inline void Miss(const CLine3&, CCollision&) {}
inline void Miss(const CVolFiber&, CCollision& collision) { collision.m_flags |= CLSN_FLAG_NEAREST; }

}  // namespace

// Tests `volume` against each sub volume it reaches on a copy of the collision.
// In nearest-hit mode the nearest hit wins; otherwise the worst result (the
// last of equals), stopping at the first penetration.
template <class T>
int CWorldVolume::TestCollisionWithSubVolumes(const T& volume, CCollision& collision,
                                              bool record) const {
    CVector3 min;
    CVector3 max;
    GetBox(volume, min, max);
    int worst = CLSN_NONE;
    for (const SubVolumeNode* n = m_subVolumes.m_head.next; n != &m_subVolumes.m_head; n = n->next) {
        const CCDBObject* sub = n->value;
        if (min.x > sub->m_max.x + kReach || max.x < sub->m_min.x - kReach || min.y > sub->m_max.y + kReach ||
            max.y < sub->m_min.y - kReach || min.z > sub->m_max.z + kReach || max.z < sub->m_min.z - kReach) {
            Miss(volume, collision);
            continue;
        }
        CCollision subCollision(collision);
        int result = sub->TestCollision(volume, subCollision, record);
        if (collision.m_flags & CLSN_FLAG_NEAREST) {
            if (result != CLSN_NONE && subCollision.m_fraction <= collision.m_fraction) {
                collision = subCollision;
                worst = result;
            }
        } else {
            if (result >= worst) {
                worst = result;
                collision = subCollision;
            }
            if (worst == CLSN_PENETRATING) {
                break;
            }
        }
    }
    return worst;
}

CWorldVolume::CWorldVolume(int capacity) {
    field_0x48 = 0;
    m_subVolumes.reserve(capacity, "World volume sub volumes");
}

CWorldVolume::~CWorldVolume() {}

// Recomputes the extents from the sub volumes (zero when there are none).
inline void CWorldVolume::UpdateExtents() {
    if (m_subVolumes.m_size != 0) {
        m_min.x = BIG_FLOAT;
        m_min.y = BIG_FLOAT;
        m_min.z = BIG_FLOAT;
        m_max.x = -m_min.x;
        m_max.y = -m_min.y;
        m_max.z = -m_min.z;
        for (SubVolumeNode* n = m_subVolumes.m_head.next; n != &m_subVolumes.m_head; n = n->next) {
            CVector3 min;
            CVector3 max;
            n->value->GetExtents(min, max);
            m_min.x = m_min.x < min.x ? m_min.x : min.x;
            m_min.y = m_min.y < min.y ? m_min.y : min.y;
            m_min.z = m_min.z < min.z ? m_min.z : min.z;
            m_max.x = m_max.x > max.x ? m_max.x : max.x;
            m_max.y = m_max.y > max.y ? m_max.y : max.y;
            m_max.z = m_max.z > max.z ? m_max.z : max.z;
        }
        return;
    }
    m_min.z = 0.0f;
    m_min.y = 0.0f;
    m_min.x = 0.0f;
    m_max.z = 0.0f;
    m_max.y = 0.0f;
    m_max.x = 0.0f;
}

void CWorldVolume::AddSubVolume(const CCDBObject& object) {
    m_subVolumes.push_back(&object);
    UpdateExtents();
}

void CWorldVolume::Clear() {
    m_subVolumes.clear();
    UpdateExtents();
}

void CWorldVolume::RemoveSubVolume(const CCDBObject& object) {
    for (SubVolumeNode* n = m_subVolumes.m_head.next; n != &m_subVolumes.m_head; n = n->next) {
        if (n->value == &object) {
            RemoveSubVolume(dwi::list_iter<const CCDBObject*>(n));
            return;
        }
    }
}

void CWorldVolume::RemoveSubVolume(dwi::list_iter<const CCDBObject*> it) {
    m_subVolumes.erase(it.m_node);
    UpdateExtents();
}

// Double dispatch: swap the roles and let the other volume test the world.
int CWorldVolume::TestCollision(const IVolume& other, CCollision& collision, bool record) const {
    collision.SwapOrder();
    return other.TestCollision(*this, collision, record);
}

int CWorldVolume::TestCollision(const CVolBox& box, CCollision& collision, bool record) const {
    return TestCollisionWithSubVolumes(box, collision, record);
}

int CWorldVolume::TestCollision(const CVolSphere& sphere, CCollision& collision, bool record) const {
    return TestCollisionWithSubVolumes(sphere, collision, record);
}

int CWorldVolume::TestCollision(const CVolCapsule& capsule, CCollision& collision, bool record) const {
    return TestCollisionWithSubVolumes(capsule, collision, record);
}

int CWorldVolume::TestCollision(const CLine3& line, CCollision& collision, bool record) const {
    return TestCollisionWithSubVolumes(line, collision, record);
}

int CWorldVolume::TestCollision(const CVolFiber& fiber, CCollision& collision, bool record) const {
    return TestCollisionWithSubVolumes(fiber, collision, record);
}

int CWorldVolume::TestCollision(const CAnimatedVolume& volume, CCollision& collision, bool record) const {
    return TestCollisionWithSubVolumes(volume, collision, record);
}

int CWorldVolume::TestCollision(const CCSGVolume& volume, CCollision& collision, bool record) const {
    collision.SwapOrder();
    return ((const IVolume&)volume).TestCollision(*this, collision, record);
}

void CWorldVolume::GetExtents(CVector3& min, CVector3& max) const {
    min.Copy(m_min);
    max.Copy(m_max);
}

int CWorldVolume::TestCollision(const CCDBObject&, CCollision&, bool) const {
    return 0;
}

int CWorldVolume::TestCollision(const CWorldVolume&, CCollision&, bool) const {
    return 0;
}

int CWorldVolume::TestCollision(CVector3, CCollision&, bool) const {
    return 0;
}

int CWorldVolume::TestCollision(const CPlane&, CCollision&, bool) const {
    return 0;
}

int CWorldVolume::TestCollision(const CTriangle&, CCollision&, bool) const {
    return 0;
}
