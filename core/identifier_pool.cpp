#include "core.hpp"
#include "structure.hpp"

#include <cstring>

#include "../infra/types.hpp"
#include "../infra/assert.hpp"
#include "../infra/range.hpp"
#include "../infra/hash.hpp"
#include "../infra/container/id_map.hpp"

#include <cstddef>
#include <immintrin.h>

struct alignas(8) IdentifierEntry
{
	u32 m_hash;

	u16 m_length;

	u8 m_attachment;

	#if COMPILER_GCC
		#pragma GCC diagnostic push
		#pragma GCC diagnostic ignored "-Wpedantic" // ISO C++ forbids flexible array member
	#endif
	char8 m_chars[];
	#if COMPILER_GCC
		#pragma GCC diagnostic pop
	#endif

	u32 hash() const noexcept
	{
		return m_hash;
	}

	bool is_equal_to_key(Range<char8> key, u32 key_hash) const noexcept
	{
		if (m_hash != key_hash || m_length != key.count())
			return false;

		const u64 count = key.count();

		const u64 ymm_count = count & ~(sizeof(__m256i) - 1);

		for (u64 i = 0; i != ymm_count; i += sizeof(__m256i))
		{			
			const __m256i own_bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(m_chars + i));

			const __m256i key_bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(key.begin() + i));

			const u32 equal_bits = static_cast<u32>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(own_bytes, key_bytes)));

			if (equal_bits != UINT32_MAX)
				return false;
		}

		const u64 remaining_count = count - ymm_count;

		if (remaining_count == 0)
			return true;

		ASSERT_OR_IGNORE(remaining_count < 32);

		const __m256i own_bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(m_chars + ymm_count));

		const __m256i key_bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(key.begin() + ymm_count));

		const u32 equal_bits = static_cast<u32>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(own_bytes, key_bytes)));

		const u32 mask = UINT32_MAX >> (32 - remaining_count);

		return (equal_bits & mask) == mask;
	}
};

static constexpr u64 IDENTIFIER_LOOKUP_RESERVE = decltype(IdentifierPool::map)::lookups_memory_size(static_cast<u32>(1) << 21);

static constexpr u32 IDENTIFIER_LOOKUP_INITIAL_COMMIT_COUNT = static_cast<u32>(1) << 15;

static constexpr u64 IDENTIFIER_ENTRY_RESERVE = (static_cast<u64>(1) << 22) * alignof(IdentifierEntry);



bool IdentifierIterator::has_next() const noexcept
{
	ASSERT_OR_IGNORE(curr <= end);

	return curr != end;
}

IdentifierEntry* IdentifierIterator::next() noexcept
{
	ASSERT_OR_IGNORE(curr < end);

	IdentifierEntry* const result = reinterpret_cast<IdentifierEntry*>(reinterpret_cast<byte*>(core->identifiers.entries.begin()) + curr * alignof(IdentifierEntry));

	const u64 size = (offsetof(IdentifierEntry, m_chars) + result->m_length + alignof(IdentifierEntry) - 1) & ~(alignof(IdentifierEntry) - 1);

	curr += static_cast<u32>(size / alignof(IdentifierEntry));

	return result;
}



IdentifierEntry* IdentifierAlloc::value_from_id(u32 id) noexcept
{
	ASSERT_OR_IGNORE(id != 0);

	ASSERT_OR_IGNORE(id * alignof(IdentifierEntry) < core->identifiers.entries.used());

	return reinterpret_cast<IdentifierEntry*>(reinterpret_cast<byte*>(core->identifiers.entries.begin()) + id * alignof(IdentifierEntry));
}

const IdentifierEntry* IdentifierAlloc::value_from_id(u32 id) const noexcept
{
	ASSERT_OR_IGNORE(id != 0);

	ASSERT_OR_IGNORE(id * alignof(IdentifierEntry) < core->identifiers.entries.used());

	return reinterpret_cast<IdentifierEntry*>(reinterpret_cast<byte*>(core->identifiers.entries.begin()) + id * alignof(IdentifierEntry));
}

u32 IdentifierAlloc::id_from_value(const IdentifierEntry* value) const noexcept
{
	ASSERT_OR_IGNORE(reinterpret_cast<const byte*>(value) > core->identifiers.entries.begin());

	ASSERT_OR_IGNORE(reinterpret_cast<const byte*>(value) < core->identifiers.entries.end());

	return static_cast<u32>((reinterpret_cast<const byte*>(value) - core->identifiers.entries.begin()) / alignof(IdentifierEntry));
}

IdentifierIterator IdentifierAlloc::values() noexcept
{
	IdentifierIterator it;
	it.core = core;
	it.curr = 1;
	it.end = core->identifiers.entries.used() / alignof(IdentifierEntry);

	return it;
}

IdentifierEntry* IdentifierAlloc::alloc(Range<char8> key, u32 key_hash) noexcept
{
	const u32 raw_size = static_cast<u32>(offsetof(IdentifierEntry, m_chars) + key.count());

	const u32 size = (raw_size + alignof(IdentifierEntry) - 1) & ~(alignof(IdentifierEntry) - 1);

	IdentifierEntry* const result = reinterpret_cast<IdentifierEntry*>(core->identifiers.entries.reserve(size));
	result->m_hash = key_hash;
	result->m_length = static_cast<u16>(key.count());
	result->m_attachment = 0;

	// We are dealing with the last entry that has been inserted in the backing
	// `ReservedVec` so far, so we can write past the end of our own allocation
	// without overwriting anything.

	const u64 count = key.count();

	const u64 ymm_count = (count + sizeof(__m256i) - 1) & ~(sizeof(__m256i) - 1);

	for (u64 i = 0; i != ymm_count; i += sizeof(__m256i))
	{
		const __m256i key_bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(key.begin() + i));

		_mm256_storeu_si256(reinterpret_cast<__m256i*>(result->m_chars + i), key_bytes);
	}

	return result;
}

void IdentifierAlloc::dealloc([[maybe_unused]] u32 id) noexcept
{
	ASSERT_UNREACHABLE;
}



INTERNAL bool identifier_pool_validate_config([[maybe_unused]] const Config* config, [[maybe_unused]] PrintSinkHandle sink) noexcept
{
	return true;
}

INTERNAL MemoryRequirements identifier_pool_memory_requirements([[maybe_unused]] const Config* config) noexcept
{
	MemoryRequirements reqs;
	reqs.count = 1;
	reqs.ranges[0].size = IDENTIFIER_LOOKUP_RESERVE + IDENTIFIER_ENTRY_RESERVE;
	reqs.ranges[0].max_offset = UINT64_MAX;

	return reqs;
}

INTERNAL void identifier_pool_init(CoreData* core, MemoryAllocation allocation) noexcept
{
	ASSERT_OR_IGNORE(allocation.ranges[0].count() == IDENTIFIER_LOOKUP_RESERVE + IDENTIFIER_ENTRY_RESERVE);

	const MutRange<byte> lookups_memory = allocation.ranges[0].mut_subrange(0, IDENTIFIER_LOOKUP_RESERVE);

	const MutRange<byte> entries_memory = allocation.ranges[0].mut_subrange(IDENTIFIER_LOOKUP_RESERVE, IDENTIFIER_ENTRY_RESERVE);

	core->identifiers.map.init(lookups_memory, IDENTIFIER_LOOKUP_INITIAL_COMMIT_COUNT, IdentifierAlloc{ core });

	core->identifiers.entries.init(entries_memory);

	(void) core->identifiers.entries.reserve(sizeof(IdentifierEntry));
}

INTERNAL void identifier_pool_cleanup(CoreData* core) noexcept
{
	(void) core;
}



INTERNAL IdentifierId id_from_identifier(CoreData* core, Range<char8> identifier) noexcept
{
	return static_cast<IdentifierId>(core->identifiers.map.id_from(identifier, strhash(reinterpret_cast<const byte*>(identifier.begin()), reinterpret_cast<const byte*>(identifier.end()))) + static_cast<u32>(IdentifierId::FirstNatural));
}

INTERNAL IdentifierId id_and_attachment_from_identifier(CoreData* core, Range<char8> identifier, u8* out_token) noexcept
{
	const IdentifierEntry* const entry = core->identifiers.map.value_from(identifier, strhash(reinterpret_cast<const byte*>(identifier.begin()), reinterpret_cast<const byte*>(identifier.end())));

	*out_token = entry->m_attachment;

	return static_cast<IdentifierId>(core->identifiers.map.id_from(entry) + static_cast<u32>(IdentifierId::FirstNatural));
}

INTERNAL void identifier_set_attachment(CoreData* core, Range<char8> identifier, u8 attachment) noexcept
{
	ASSERT_OR_IGNORE(attachment != 0);

	IdentifierEntry* const entry = core->identifiers.map.value_from(identifier, strhash(reinterpret_cast<const byte*>(identifier.begin()), reinterpret_cast<const byte*>(identifier.end())));

	ASSERT_OR_IGNORE(entry->m_attachment == 0);

	entry->m_attachment = attachment;
}

INTERNAL Range<char8> identifier_name_from_id(const CoreData* core, IdentifierId id) noexcept
{
	ASSERT_OR_IGNORE(id >= IdentifierId::FirstNatural);

	const IdentifierEntry* const entry = core->identifiers.map.value_from(static_cast<u32>(id) - static_cast<u32>(IdentifierId::FirstNatural));

	return Range<char8>{ entry->m_chars, entry->m_length };
}



INTERNAL void identifier_pool_metrics(const CoreData* core, PrintSinkHandle unbuffered_sink) noexcept
{
	char8 buffer[16384];

	PrintSink buffered_sink = print_make_buffered_sink(unbuffered_sink, MutRange{ buffer });

	PrintSinkHandle const sink = &buffered_sink;

	IdMapMetrics metrics;

	core->identifiers.map.compute_metrics(&metrics);

	print_noflush(sink,
		"########## Identifier Pool Metrics ##########\n"
		"Used:  .  .  .  .  .  .  .  .  .  .  %\n"
		"Committed:   .  .  .  .  .  .  .  .  %\n"
		"Fingerprint collisions in Probe Seq: %\n"
		"Rehashes:    .  .  .  .  .  .  .  .  %\n"
		"Rehashes due to probe seq overruns:  %\n"
		"Probe seq length distribution:\n",
		metrics.lookup_used,
		metrics.lookup_commit,
		metrics.relevant_hash_fingerprint_collisions,
		metrics.rehash_count,
		metrics.psl_rehash_count
	);

	u32 max_psl_bucket_count = 0;

	u64 max_nonzero_psl_index = 0;

	for (u64 i = 0; i != array_count(metrics.psl_histogram); ++i)
	{
		if (max_psl_bucket_count < metrics.psl_histogram[i])
			max_psl_bucket_count = metrics.psl_histogram[i];

		if (metrics.psl_histogram[i] != 0)
			max_nonzero_psl_index = i;
	}

	for (u64 i = 0; i != max_nonzero_psl_index + 1; ++i)
	{
		u32 bar_size = metrics.psl_histogram[i] * 80 / max_psl_bucket_count;

		if (bar_size == 0 && metrics.psl_histogram[i] != 0)
			bar_size = 1;

		print_noflush(sink, "\t%[> 2] - %[> 6] |%[>#%]\n", i, metrics.psl_histogram[i], "", bar_size);
	}

	print_noflush(sink, "Run lengths (% overlong):\n", metrics.overlong_runs);

	u32 max_run_bucket_count = 0;

	u64 max_nonzero_run_index = 0;

	for (u64 i = 0; i != array_count(metrics.run_histogram); ++i)
	{
		if (max_run_bucket_count < metrics.run_histogram[i])
			max_run_bucket_count = metrics.run_histogram[i];

		if (metrics.run_histogram[i] != 0)
			max_nonzero_run_index = i;
	}

	for (u64 i = 1; i != max_nonzero_run_index + 1; ++i)
	{
		u32 bar_size = metrics.run_histogram[i] * 80 / max_run_bucket_count;

		if (bar_size == 0 && metrics.run_histogram[i] != 0)
			bar_size = 1;

		print_noflush(sink, "\t%[> 2] - %[> 6] |%[>#%]\n", i, metrics.run_histogram[i], "", bar_size);
	}

	if (metrics.overlong_runs != 0)
	{
		print_noflush(sink, "Longest overlong run lengths:\n");

		const u64 count = metrics.overlong_runs < array_count(metrics.longest_runs) ? metrics.overlong_runs : array_count(metrics.longest_runs);

		for (u64 i = 0; i != count; ++i)
			print_noflush(sink, "\t%\n", metrics.longest_runs[i]);
	}
}
