#pragma once
// In place of the ModdingSDK's: an actor the mod has made. It is there at the next Update().
#include "botw/actors.hpp"

namespace botw {

class Puppet {
public:
    bool Make(const char* actor, const Matrix& at) {
        m_Asked = true;
        m_New = {};
        m_New.name = actor;
        m_New.at = at;
        if (m_New.name.starts_with("Weapon_")) m_New.life = 1;
        return true;
    }
    void Update() {
        if (!m_Asked) return;
        m_Asked = false;
        m_Actor = Address(g_Actors.emplace_back(m_New));
    }
    bool Here() const {
        for (FakeActor& a : g_Actors) if (Address(a) == m_Actor && a.awake) return true;
        return false;
    }
    bool OnItsWay() const { return m_Asked; }
    void Remove() {
        if (Here()) g_Actors.remove_if([&](const FakeActor& a) { return &a == &Of(m_Actor); });
        Leave();
    }
    void Leave() { m_Actor = 0; m_Asked = false; }
    uintptr_t Actor() const { return Here() ? m_Actor : 0; }

private:
    FakeActor m_New;
    uintptr_t m_Actor = 0;
    bool m_Asked = false;
};

}  // namespace botw
