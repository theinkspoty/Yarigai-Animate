/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Fila circular SPSC lock-free (spec §3.4.A): produtor = thread de entrada
 * (QTabletEvent), consumidor = laço de renderização. Contadores monotônicos
 * de 64 bits — sem ABA e sem travas no hot path. */

#pragma once

#include <array>
#include <atomic>
#include <cstddef>

namespace yarigai {

template <typename T, std::size_t Capacity>
class SpscRing {
    static_assert(Capacity > 0 && (Capacity & (Capacity - 1)) == 0,
                  "Capacity deve ser potência de 2");

public:
    /* Falso somente se a fila está cheia (nunca bloqueia). */
    bool push(const T& value)
    {
        const std::size_t w = head_.load(std::memory_order_relaxed);
        if (w - tail_.load(std::memory_order_acquire) >= Capacity) {
            return false;
        }
        buf_[w & (Capacity - 1)] = value;
        head_.store(w + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& out)
    {
        const std::size_t r = tail_.load(std::memory_order_relaxed);
        if (r == head_.load(std::memory_order_acquire)) {
            return false;
        }
        out = buf_[r & (Capacity - 1)];
        tail_.store(r + 1, std::memory_order_release);
        return true;
    }

private:
    std::array<T, Capacity> buf_{};
    std::atomic<std::size_t> head_{0}; /* próximo índice de escrita */
    std::atomic<std::size_t> tail_{0}; /* próximo índice de leitura  */
};

} // namespace yarigai
