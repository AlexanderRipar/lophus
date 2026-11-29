#ifndef CORE_STRUCTURE_INCLUDE_GUARD
#define CORE_STRUCTURE_INCLUDE_GUARD

#include "core.hpp"

#include "../infra/types.hpp"
#include "../infra/range.hpp"
#include "../infra/container/id_map.hpp"
#include "../infra/container/reserved_vec.hpp"
#include "../infra/container/reserved_byte_stack.hpp"
#include "../infra/minos/minos.hpp"

#include <csetjmp>

struct AstPool
{
	ReservedVec<AstNode> nodes;

	ReservedVec<SourceId> sources;

	ReservedVec<AstNode> node_builder;

	ReservedVec<SourceId> source_builder;

	ReservedVec<u64> attachment_lists;
};



struct ErrorSink
{
	u32 error_count;

	u8 source_tab_size;

	Maybe<PrintSinkHandle> sink;

	ReservedVec<ErrorRecord> records;
};



struct IdentifierEntry;

struct IdentifierIterator
{
	CoreData* core;

	u32 curr;

	u32 end;

	bool has_next() const noexcept;

	IdentifierEntry* next() noexcept;
};

struct IdentifierAlloc
{
	CoreData* core;

	IdentifierEntry* value_from_id(u32 id) noexcept;

	const IdentifierEntry* value_from_id(u32 id) const noexcept;

	u32 id_from_value(const IdentifierEntry* value) const noexcept;

	IdentifierIterator values() noexcept;

	IdentifierEntry* alloc(Range<char8> key, u32 key_hash) noexcept;

	void dealloc(u32 id) noexcept;
};

struct IdentifierPool
{
	IdMap<Range<char8>, IdentifierEntry, IdentifierAlloc> map;

	ReservedVec<byte> entries;
};



enum class ScopeMapKind : u8;

struct ScopeMap;

struct LexicalAnalyser
{
	s32 scopes_top;

	SourceFileId active_file_id;

	bool has_error;

	SourceFileId prelude_file_id;

	ScopeMap* scopes[MAX_AST_DEPTH];

	ScopeMap* closures[MAX_AST_DEPTH];
};



enum class Token : u8;

struct Lexeme
{
	Token token;

	SourceId source_id;

	union
	{
		CompIntegerValue integer_value;

		CompFloatValue float_value;

		u32 char_value;

		IdentifierId identifier_id;

		Builtin builtin;

		struct
		{
			CoreId value_begin;

			u32 value_size;
		} string;
	};

	Lexeme() noexcept = default;

	Lexeme(Token token) noexcept : token{ token } {}
};

enum class LexerTokenKind : u8 {
	Number, // 0.........
	Ident_or_keyword, // (a-zA-Z) (a-zA-Z0-9_)+
	Builtin_or_wildcard,              // '_' ( 'a' - 'z' | 'A' - 'Z' | '0' - '9' | '_' )+    --- Only if is_std == true

	OpMemberOrRef,        // .
	DoubleDot,            // ..
	ArrayInitializer,     // .[
	CompositeInitializer, // .{
	BracketR,             // ]
	BracketL,             // [
	CurlyR,               // }
	CurlyL,               // {
	ParenR,               // )
	ParenL,               // (
	//KwdEval,              // eval
	//KwdTry,               // try
	//KwdDefer,             // defer
	//KwdDistinct,          // distinct
	UOpNot,               // ~
	UOpLogNot,            // !
	TypOptPtr,            // ?
	TypVar,               // ...
	TypTailArray,         // [...]
	TypMultiPtr,          // [*]
	TypOptMultiPtr,       // [?]
	TypSlice,             // []
	OpMulOrTypPtr,        // *
	OpSub,                // -
	OpAdd,                // +
	OpDiv,                // /
	OpAddTC,              // +:
	OpSubTC,              // -:
	OpMulTC,              // *:
	OpMod,                // %
	UOpAddr,              // .&
	UOpDeref,             // .*
	OpAnd,                // &
	OpOr,                 // |
	OpXor,                // ^
	OpShl,                // <<
	OpShr,                // >>
	OpLogAnd,             // &&
	OpLogOr,              // ||
	OpLt,                 // <
	OpGt,                 // >
	OpLe,                 // <=
	OpGe,                 // >=
	OpNe,                 // !=
	OpEq,                 // ==
	OpSet,                // =
	OpSetAdd,             // +=
	OpSetSub,             // -=
	OpSetMul,             // *=
	OpSetDiv,             // /=
	OpSetAddTC,           // +:=
	OpSetSubTC,           // -:=
	OpSetMulTC,           // *:=
	OpSetMod,             // %=
	OpSetAnd,             // &=
	OpSetOr,              // |=
	OpSetXor,             // ^=
	OpSetShl,             // <<=
	OpSetShr,             // >>=
	Colon,                // :
	Comma,                // ,
	ThinArrowL,           // <-
	ThinArrowR,           // ->
	WideArrowR,           // =>
	Pragma,               // #
	//LitInteger,           // ( '0' - '9' )+
	//LitFloat,             // ( '0' - '9' )+ '.' ( '0' - '9' )+
	LitChar,              // '\'' .* '\''
	LitString,            // '"' .* '"'
	//Ident,                // ( 'a' - 'z' | 'A' - 'Z' ) ( 'a' - 'z' | 'A' - 'Z' | '0' - '9' | '_' )*
	//Builtin,              // '_' ( 'a' - 'z' | 'A' - 'Z' | '0' - '9' | '_' )+    --- Only if is_std == true
	//Wildcard,             // _
	END_OF_SOURCE,
};

struct LexerToken {
	u32 start;
	u16 size;

	Token token;
};

static_assert(sizeof(LexerToken) == 8);

#ifdef COMPILER_MSVC
	#pragma warning(push)
	#pragma warning(disable : 4324) // structure was padded due to alignment specifier
#endif
struct Parser
{
	const char8* curr;

	const char8* begin;

	const char8* end;

	ReservedVec<Token> tokens;

	u32 current_token;

	// these two represent a bitstring over the input file.
	// a 1 at some position indicates a respective token start/end.
	ReservedVec<u64> token_starts;

	ReservedVec<u64> token_ends;

	u32 current_start_pos;

	u32 current_end_pos;

	u32 source_id_base;

	bool is_std;

	TypeId u8_type_id;

	bool has_errors;

	bool suppress_errors;

	jmp_buf error_jump_buffer;
};
#ifdef COMPILER_MSVC
	#pragma warning(pop)
#endif



struct SourceFileByPathEntry;

struct SourceFileByPathIterator
{
	CoreData* core;

	u32 curr;

	u32 end;

	bool has_next() const noexcept;

	SourceFileByPathEntry* next() noexcept;
};

struct SourceFileByPathAlloc
{
	CoreData* core;

	SourceFileByPathEntry* value_from_id(u32 id) noexcept;

	const SourceFileByPathEntry* value_from_id(u32 id) const noexcept;

	u32 id_from_value(const SourceFileByPathEntry* value) const noexcept;

	SourceFileByPathIterator values() noexcept;

	SourceFileByPathEntry* alloc(Range<char8> key, u32 key_hash) noexcept;

	void dealloc(u32 id) noexcept;
};

struct SourceFileByIdEntry;

struct SourceFileByIdIterator
{
	CoreData* core;

	u32 curr;

	u32 end;

	bool has_next() const noexcept;

	SourceFileByIdEntry* next() noexcept;
};

struct SourceFileByIdAlloc
{
	CoreData* core;

	SourceFileByIdEntry* value_from_id(u32 id) noexcept;

	const SourceFileByIdEntry* value_from_id(u32 id) const noexcept;

	u32 id_from_value(const SourceFileByIdEntry* value) const noexcept;

	SourceFileByIdIterator values() noexcept;

	SourceFileByIdEntry* alloc(minos::FileIdentity key, u32 key_hash) noexcept;

	void dealloc(u32 id) noexcept;
};

struct SourceReader
{
	IdMap<Range<char8>, SourceFileByPathEntry, SourceFileByPathAlloc> known_files_by_path;

	IdMap<minos::FileIdentity, SourceFileByIdEntry, SourceFileByIdAlloc> known_files_by_identity;

	ReservedVec<byte> path_entries;

	ReservedVec<SourceFileByIdEntry> id_entries;

	char8* buffer_begin;

	u32 buffer_used;

	u32 buffer_reserve;

	SourceFileId buffer_source_file_id;

	u32 curr_source_id_base;

	u32 source_file_count;
};



struct HolotypeInit;

struct Holotype;

struct ImplInit;

struct ImplEntry;

struct HolotypeIterator
{
	CoreData* core;

	u32 curr;

	u32 end;

	bool has_next() const noexcept;

	Holotype* next() noexcept;
};

struct HolotypeAlloc
{
	CoreData* core;

	Holotype* value_from_id(u32 id) noexcept;

	const Holotype* value_from_id(u32 id) const noexcept;

	u32 id_from_value(const Holotype* value) const noexcept;

	HolotypeIterator values() noexcept;

	Holotype* alloc(HolotypeInit key, u32 key_hash) noexcept;

	void dealloc(u32 id) noexcept;
};

struct TypePool
{
	IdMap<HolotypeInit, Holotype, HolotypeAlloc> holotypes;

	ReservedVec<Holotype> holotype_entries;

	CoreId simple_type_base_id;
};



static constexpr u8 COMP_HEAP_MIN_ALLOCATION_SIZE_LOG2 = 4;

static constexpr u8 COMP_HEAP_MAX_FREELIST_SIZE_LOG2 = 18;

static constexpr u64 COMP_HEAP_MIN_ALLOCATION_SIZE = 1 << COMP_HEAP_MIN_ALLOCATION_SIZE_LOG2;

static constexpr u64 COMP_HEAP_MAX_FREELIST_SIZE = 1 << COMP_HEAP_MAX_FREELIST_SIZE_LOG2;

static constexpr u64 COMP_HEAP_ZERO_ADDRESS_MASK = COMP_HEAP_MIN_ALLOCATION_SIZE - 1;

struct CompHeap
{
	byte* memory;

	u64 used;

	u64 reserve;

	u64* leak_bitmap;

	u64* begin_bitmap;

	u64* header_bitmap;

	u64* gc_bitmap;

	u32 freelists[COMP_HEAP_MAX_FREELIST_SIZE_LOG2 - COMP_HEAP_MIN_ALLOCATION_SIZE_LOG2];
};



struct TempStack
{
	ReservedVec<byte> memory;
};



struct Code2Fixup;

#ifdef COMPILER_MSVC
	#pragma warning(push)
	#pragma warning(disable : 4324) // structure was padded due to alignment specifier
#endif
struct Code2Pool
{
	ReservedVec<u32> codes;

	ReservedVec<Code2Fixup> fixups;

	jmp_buf error_jmp_buf;

	u16 return_out;

	u16 break_out;
};
#ifdef COMPILER_MSVC
	#pragma warning(pop)
#endif



struct TypecheckValue;

struct TypecheckActivation;

struct Typechecker
{
	ReservedByteStack activations;

	ReservedByteStack values;

	ReservedByteStack locations;

	TypeId active_file_type;

	TypeId builtin_types[static_cast<u8>(Builtin::MAX)];

	CallableValue builtin_functions[static_cast<u8>(Builtin::MAX)];

	bool is_ok;
};



static constexpr u64 MAX_MEMORY_RANGE_REQUIREMENTS_COUNT = 2;

static constexpr u64 CORE_MEMBER_COUNT = 10;

struct MemoryRangeRequirement
{
	u64 size;

	u64 max_offset;
};

struct MemoryRequirements
{
	u32 count;

	MemoryRangeRequirement ranges[MAX_MEMORY_RANGE_REQUIREMENTS_COUNT];
};

struct MemoryAllocation
{
	MutRange<byte> ranges[MAX_MEMORY_RANGE_REQUIREMENTS_COUNT];
};

struct RangeAllocation
{
	u64 begin;

	u64 size;
};

struct CoreMemoryLayout
{
	u64 allocation_size;

	RangeAllocation allocations[CORE_MEMBER_COUNT * MAX_MEMORY_RANGE_REQUIREMENTS_COUNT];
};



struct CoreData
{
	const Config* config;

	CompHeap heap;

	TempStack temp;

	AstPool asts;

	ErrorSink errors;

	IdentifierPool identifiers;

	Parser parser;

	SourceReader reader;

	TypePool types;

	LexicalAnalyser lex;

	Code2Pool code2;

	Typechecker typecheck;

	CoreMemoryLayout memory_layout;

	Maybe<minos::AccessViolationContHandle> access_violation_handler;
};

#endif // CORE_STRUCTURE_INCLUDE_GUARD
