#ifndef RESERVED_VEC_INCLUDE_GUARD
#define RESERVED_VEC_INCLUDE_GUARD

#include "../types.hpp"
#include "../assert.hpp"
#include "../panic.hpp"
#include "../math.hpp"
#include "../range.hpp"
#include "../minos/minos.hpp"

#include <limits>
#include <cstring>

template<typename T, typename Index = u32>
struct ReservedVec
{
private:

	T* m_memory;

	Index m_used;

	Index m_reserved;

public:

	void init(MutRange<byte> memory) noexcept
	{
		const u64 page_size = minos::page_bytes();

		ASSERT_OR_IGNORE(reinterpret_cast<u64>(memory.begin()) % alignof(T) == 0 && memory.count() % sizeof(T) == 0);

		ASSERT_OR_IGNORE((reinterpret_cast<u64>(memory.begin()) & (page_size - 1)) == 0 && (memory.count() & (page_size - 1)) == 0);

		ASSERT_OR_IGNORE(memory.count() % sizeof(T) == 0 && memory.count() / sizeof(T) <= std::numeric_limits<Index>::max());

		ASSERT_OR_IGNORE(memory.count() != 0);

		m_memory = reinterpret_cast<T*>(memory.begin());

		m_used = 0;

		m_reserved = static_cast<Index>(memory.count() / sizeof(T));

		minos::mem_set_access(memory.end() - page_size, 1, minos::Access::None);
	}

	void append(const T& data) noexcept
	{
		append(&data, 1);
	}

	void append(const T* data, Index count) noexcept
	{
		memcpy(m_memory + m_used, data, count * sizeof(T));

		m_used += count;
	}

	void append_exact(const void* data, Index bytes) noexcept
	{
		ASSERT_OR_IGNORE(bytes % sizeof(T) == 0);

		const Index count = bytes / sizeof(T);

		memcpy(m_memory + m_used, data, count * sizeof(T));

		m_used += count;
	}

	void append_padded(const void* data, Index bytes) noexcept
	{
		const Index count = (bytes + sizeof(T) - 1) / sizeof(T);

		memcpy(m_memory + m_used, data, count * sizeof(T));

		m_used += count;
	}

	T* reserve() noexcept
	{
		m_used += 1;

		return m_memory + m_used - 1;
	}

	T* reserve(Index count) noexcept
	{
		m_used += count;

		return m_memory + m_used - count;
	}

	void* reserve_exact(Index bytes) noexcept
	{
		ASSERT_OR_IGNORE(bytes % sizeof(T) == 0);

		const Index count = bytes / sizeof(T);

		void* const result = m_memory + m_used;

		m_used += count;

		return result;
	}

	void* reserve_padded(Index bytes) noexcept
	{
		const Index count = (bytes + sizeof(T) - 1) / sizeof(T);

		void* const result = m_memory + m_used;

		m_used += count;

		return result;
	}

	void pad_to_alignment(u32 alignment) noexcept
	{
		static_assert(is_pow2(sizeof(T)));

		ASSERT_OR_IGNORE(is_pow2(alignment));

		if (alignment < sizeof(T))
			return;

		const u32 new_used = next_multiple(m_used, static_cast<Index>(alignment / sizeof(T)));

		m_used = new_used;
	}

	void reset(Index preserved_commit = std::numeric_limits<Index>::max()) noexcept
	{
		m_used = 0;

		if (preserved_commit >= m_used)
			return;

		const u32 page_bytes = minos::page_bytes();

		const u64 new_commit = static_cast<u64>(m_used * sizeof(T) + page_bytes - 1) & ~static_cast<u64>(page_bytes - 1);

		minos::mem_reset(reinterpret_cast<byte*>(m_memory) + new_commit, m_reserved * sizeof(T) - new_commit);
	}

	T& top() noexcept
	{
		ASSERT_OR_IGNORE(m_used != 0);

		return m_memory[m_used - 1];
	}

	const T& top() const noexcept
	{
		ASSERT_OR_IGNORE(m_used != 0);

		return m_memory[m_used - 1];
	}

	void pop_by(Index count) noexcept
	{
		ASSERT_OR_IGNORE(count <= m_used);

		m_used -= count;
	}

	void pop_to(Index count) noexcept
	{
		ASSERT_OR_IGNORE(count <= m_used);

		m_used = count;
	}

	void free_region(void* begin, Index count) noexcept
	{
		ASSERT_OR_IGNORE(begin >= m_memory && static_cast<byte*>(begin) + count < m_memory + m_reserved);

		minos::mem_reset(begin, count);
	}

	void free_region(void* begin, void* end) noexcept
	{
		free_region(begin, static_cast<Index>(static_cast<byte*>(end) - static_cast<byte*>(begin)));
	}

	T* begin() noexcept
	{
		return m_memory;
	}

	const T* begin() const noexcept
	{
		return m_memory;
	}

	T* end() noexcept
	{
		return m_memory + m_used;
	}

	const T* end() const noexcept
	{
		return m_memory + m_used;
	}

	Index used() const noexcept
	{
		return m_used;
	}

	Index reserved() const noexcept
	{
		return m_reserved;
	}
};

#endif // RESERVED_VEC_INCLUDE_GUARD
