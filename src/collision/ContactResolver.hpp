#pragma once

#include "core/PrecompiledHeader.hpp"

class ContactManifold;

class ContactResolver {
   public:
    // Contact normals point from manifold.a to manifold.b. For the ground and
    // trees, a is entt::null. Characters are always a.
    static void resolveContacts(const std::vector<ContactManifold>& manifolds);
};
