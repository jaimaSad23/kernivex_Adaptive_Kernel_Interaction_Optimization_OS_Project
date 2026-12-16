#include "test_framework.hpp"
#include "kernivex/memory/bounded_queue.hpp"
#include "kernivex/core/platform.hpp"
#include <array>
#include <atomic>
#include <limits>
#include <thread>
#include <type_traits>
#include <utility>

using namespace kernivex;
using namespace kernivex::memory;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
constexpr auto frame_bytes = protocol::max_frame;

namespace {
BufferLease acquire(BufferPool& pool) {
    BufferLease result;
    KX_CHECK(pool.acquire(result) == Flow::ok);
    return result;
}
}

KX_TEST(m03_budget_shared_reservations) {
    Budget budget;
    auto second = budget;
    auto max = second.reserve(Budget::default_limit);
    KX_CHECK(max && budget.usage().current == 32 * 1024 * 1024);
    KX_CHECK(!budget.reserve(1));
    KX_CHECK(!budget.reserve(std::numeric_limits<std::size_t>::max()));
    auto moved = std::move(*max);
    max.reset();
    KX_CHECK(budget.usage().current == budget.usage().limit);
    KX_CHECK(!budget.reserve(0));
    Budget limited(2 * frame_bytes);
    {
        BufferPool first(limited, 1);
        BufferPool second_pool(limited, 1);
        KX_CHECK(limited.usage().peak == 2 * frame_bytes);
        bool refused = false;
        try { BufferPool excess(limited, 1); } catch (const std::bad_alloc&) { refused = true; }
        KX_CHECK(refused && limited.usage().current == limited.usage().limit);
    }
    KX_CHECK(limited.usage().current == 0 && limited.usage().peak == 2 * frame_bytes);
}

KX_TEST(m03_pool_dimensions_and_batch_slots) {
    Budget budget(4 * frame_bytes);
    auto invalid = [&](std::size_t slots, std::size_t width) {
        try { BufferPool bad(budget, slots, width); } catch (const std::invalid_argument&) { return true; }
        return false;
    };
    KX_CHECK(invalid(0, frame_bytes) && invalid(1, 0) && invalid(1, frame_bytes - 1));
    KX_CHECK(invalid(std::numeric_limits<std::size_t>::max(), frame_bytes));
    KX_CHECK(budget.usage().peak == 0);
    BufferPool batch(budget, 2, 2 * frame_bytes);
    auto b = acquire(batch);
    KX_CHECK(b.storage().size() == 2 * frame_bytes);
    KX_CHECK(b.set_size(2 * frame_bytes));
    KX_CHECK(!b.set_size(2 * frame_bytes + 1) && b.bytes().size() == 2 * frame_bytes);
}

KX_TEST(m03_lease_move_lifetime_and_reuse) {
    static_assert(!std::is_copy_constructible_v<BufferLease>);
    static_assert(std::is_nothrow_move_assignable_v<BufferLease>);
    Budget budget;
    BufferLease survivor;
    {
        BufferPool pool(budget, 2);
        auto a = acquire(pool);
        auto b = acquire(pool);
        auto* old = a.storage().data();
        b.storage()[0] = 91;
        KX_CHECK(b.set_size(1));
        a = std::move(b);
        KX_CHECK(!b && b.bytes().empty() && !b.set_size(1));
        KX_CHECK(a.bytes().front() == 91);
        auto reused = acquire(pool);
        KX_CHECK(reused.bytes().empty() && reused.storage().data() == old);
        KX_CHECK(pool.acquire(reused) == Flow::invalid);
        survivor = std::move(a);
    }
    KX_CHECK(budget.usage().current == 2 * frame_bytes && survivor.bytes().front() == 91);
    MEMORY_BASIC_INFORMATION info{};
    KX_CHECK(::VirtualQuery(survivor.bytes().data(), &info, sizeof(info)) == sizeof(info));
    KX_CHECK(info.State == MEM_COMMIT);
    survivor.reset();
    survivor.reset();
    KX_CHECK(budget.usage().current == 0);
}

KX_TEST(m03_pool_exhaustion_and_timeout) {
    Budget budget(frame_bytes);
    BufferPool pool(budget, 1);
    auto active = acquire(pool);
    BufferLease out;
    KX_CHECK(pool.acquire(out) == Flow::would_block);
    const auto deadline = Clock::now() + 15ms;
    KX_CHECK(pool.acquire(out, deadline) == Flow::timeout && Clock::now() >= deadline);
    auto* address = active.storage().data();
    active.reset();
    KX_CHECK(pool.acquire(out) == Flow::ok && out.storage().data() == address);
    pool.close();
    KX_CHECK(out.set_size(1));
    out.reset();
    KX_CHECK(pool.acquire(out) == Flow::closed && !out);
}

KX_TEST(m03_queue_fifo_wrap_and_close) {
    Budget budget;
    BufferPool pool(budget, 3);
    BoundedQueue queue(2);
    BufferLease item, out;
    KX_CHECK(queue.push(item) == Flow::invalid);
    KX_CHECK(queue.pop(out) == Flow::would_block);
    for (std::uint8_t i = 0; i < 3; ++i) {
        item = acquire(pool);
        item.storage()[0] = i;
        KX_CHECK(item.set_size(1));
        if (i == 2) {
            KX_CHECK(queue.push(item) == Flow::would_block && item.bytes().front() == 2);
            KX_CHECK(queue.pop(out) == Flow::ok && out.bytes().front() == 0);
            KX_CHECK(queue.pop(out) == Flow::invalid);
            out.reset();
        }
        KX_CHECK(queue.push(item) == Flow::ok && !item);
    }
    queue.close();
    queue.close();
    item = acquire(pool);
    KX_CHECK(queue.push(item) == Flow::closed && item);
    for (int i : {1, 2}) {
        KX_CHECK(queue.pop(out) == Flow::ok && out.bytes().front() == i);
        out.reset();
    }
    KX_CHECK(queue.pop(out) == Flow::closed);
}

KX_TEST(m03_queue_timeouts_preserve_owner) {
    Budget budget;
    BufferPool pool(budget, 2);
    BoundedQueue queue(1);
    auto first = acquire(pool);
    auto retry = acquire(pool);
    auto* data = retry.storage().data();
    BufferLease out;
    auto deadline = Clock::now() + 15ms;
    KX_CHECK(queue.pop(out, deadline) == Flow::timeout && !out && Clock::now() >= deadline);
    KX_CHECK(queue.push(first) == Flow::ok);
    deadline = Clock::now() + 15ms;
    KX_CHECK(queue.push(retry, deadline) == Flow::timeout && Clock::now() >= deadline);
    KX_CHECK(retry.storage().data() == data);
    KX_CHECK(queue.pop(out) == Flow::ok);
    out.reset();
    KX_CHECK(queue.push(retry) == Flow::ok && !retry);
    KX_CHECK(queue.pop(out) == Flow::ok && out.storage().data() == data);
}

KX_TEST(m03_close_releases_waiters) {
    Budget budget;
    BufferPool pool(budget, 2);
    BoundedQueue empty(1), full(1);
    auto first = acquire(pool), second = acquire(pool);
    KX_CHECK(full.push(first) == Flow::ok);
    const auto deadline = Clock::now() + 5s;
    std::array<Flow, 3> results{};
    std::atomic<unsigned> started = 0;
    std::jthread reader([&] {
        BufferLease out; ++started;
        results[0] = empty.pop(out, deadline);
    });
    std::jthread writer([&] {
        ++started; results[1] = full.push(second, deadline);
    });
    std::jthread allocator([&] {
        BufferLease out; ++started;
        results[2] = pool.acquire(out, deadline);
    });
    while (started.load() < 3 && Clock::now() < deadline) std::this_thread::yield();
    empty.close(); full.close(); pool.close();
    reader.join(); writer.join(); allocator.join();
    KX_CHECK(started == 3 && second);
    for (auto value : results) KX_CHECK(value == Flow::closed);
}

KX_TEST(m03_queue_releases_undrained_leases) {
    Budget budget(frame_bytes);
    {
        BoundedQueue queue(1);
        {
            BufferPool pool(budget, 1);
            auto item = acquire(pool);
            KX_CHECK(queue.push(item) == Flow::ok);
        }
        KX_CHECK(budget.usage().current == frame_bytes);
    }
    KX_CHECK(budget.usage().current == 0);
}

// Two producers share one two-entry queue and one four-slot pool. Each is an
// independent sequence domain. Validate every message exactly once in producer order.
KX_TEST(m03_bounded_concurrent_frame_stress) {
    constexpr std::uint64_t count = 50000;
    Budget budget(4 * frame_bytes);
    BufferPool pool(budget, 4);
    BoundedQueue queue(2);
    const auto until = Clock::now() + 20s;
    std::atomic<bool> failed = false;
    auto stop = [&] { failed = true; queue.close(); pool.close(); };
    auto produce = [&](std::uint8_t source) {
        protocol::SequenceIds ids;
        for (std::uint64_t i = 1; i <= count && !failed; ++i) {
            BufferLease item;
            if (pool.acquire(item, until) != Flow::ok) { stop(); return; }
            std::array<std::uint8_t, 2> payload{source, static_cast<std::uint8_t>(i)};
            auto id = ids.next();
            if (!id) { stop(); return; }
            auto size = protocol::encode(protocol::Channel::data,
                {protocol::Type::data, 1, id.value(), 0}, payload, item.storage());
            if (!size || !item.set_size(size.value()) || queue.push(item, until) != Flow::ok) {
                stop(); return;
            }
        }
    };
    std::jthread a(produce, std::uint8_t{0}), b(produce, std::uint8_t{1});
    std::array<protocol::DataOrder, 2> order;
    for (std::uint64_t i = 0; i < 2 * count; ++i) {
        BufferLease item;
        if (Clock::now() >= until || queue.pop(item, until) != Flow::ok) { stop(); break; }
        auto frame = protocol::decode(protocol::Channel::data, item.bytes());
        if (!frame || frame.value().payload.size() != 2) { stop(); break; }
        const auto payload = frame.value().payload;
        const auto& fields = frame.value().fields;
        if (payload[0] >= order.size() || payload[1] != static_cast<std::uint8_t>(fields.sequence)
            || !order[payload[0]].accept(fields, 1)) { stop(); break; }
    }
    a.join(); b.join();
    KX_CHECK(!failed && order[0].last() == count && order[1].last() == count);
    BufferLease out;
    KX_CHECK(queue.pop(out) == Flow::would_block);
    std::array<BufferLease, 4> all;
    for (auto& lease : all) KX_CHECK(pool.acquire(lease) == Flow::ok);
    KX_CHECK(pool.acquire(out) == Flow::would_block);
    KX_CHECK(budget.usage().peak == 4 * frame_bytes);
}

KX_TEST(m03_bounded_pool_turnover_stress) {
    Budget budget(2 * frame_bytes);
    BufferPool pool(budget, 2);
    auto a = acquire(pool), b = acquire(pool);
    const auto addresses = std::array{a.storage().data(), b.storage().data()};
    a.reset();
    b.reset();
    std::array<std::atomic<bool>, 2> occupied{};
    std::atomic<bool> failed = false;
    const auto until = Clock::now() + 10s;
    auto worker = [&](std::uint8_t marker) {
        for (unsigned i = 0; i < 5000 && !failed; ++i) {
            BufferLease item;
            if (Clock::now() >= until || pool.acquire(item, until) != Flow::ok) {
                failed = true;
                return;
            }
            const auto bytes = item.storage();
            const unsigned index = bytes.data() == addresses[0] ? 0 : 1;
            if (bytes.data() != addresses[index] || occupied[index].exchange(true)) {
                failed = true;
                return;
            }
            bytes.front() = marker;
            bytes.back() = static_cast<std::uint8_t>(i);
            std::this_thread::yield();
            if (bytes.front() != marker || bytes.back() != static_cast<std::uint8_t>(i))
                failed = true;
            occupied[index] = false;
        }
    };
    {
        std::array<std::jthread, 4> workers;
        for (std::size_t i = 0; i < workers.size(); ++i)
            workers[i] = std::jthread(worker, static_cast<std::uint8_t>(i + 1));
    }
    KX_CHECK(!failed && !occupied[0] && !occupied[1]);
    KX_CHECK(budget.usage().peak == 2 * frame_bytes);
    a = acquire(pool);
    b = acquire(pool);
    KX_CHECK(a.storage().data() != b.storage().data());
}
