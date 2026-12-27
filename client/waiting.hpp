#pragma once
// What waits to be sent, in order. Whoever uses one keeps other threads out.
namespace mp {

template <class T, unsigned N> class Waiting {
public:
    bool Add(const T& t) {                                 // false: full
        if (m_In - m_Out == N) return false;
        m_All[m_In++ % N] = t;
        return true;
    }
    const T* First() const { return m_In == m_Out ? nullptr : &m_All[m_Out % N]; }
    void Drop() { ++m_Out; }                               // the first one

private:
    T m_All[N];
    unsigned m_In = 0, m_Out = 0;
};

}  // namespace mp
