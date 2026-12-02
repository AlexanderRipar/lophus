#include "core.hpp"
#include "structure.hpp"

#include "../infra/types.hpp"
#include "../infra/assert.hpp"
#include "../infra/math.hpp"
#include "../infra/range.hpp"
#include "../infra/hash.hpp"
#include "../infra/container/reserved_vec.hpp"
#include "../diag/diag.hpp"

#include <cstdlib>
#include <csetjmp>
#include <errno.h>
#include <immintrin.h>

static constexpr u32 TOKENS_RESERVE = 1 << 23;

static constexpr u32 MAX_STRING_LITERAL_BYTES = 65536;

enum class Token : u8
{
		EMPTY = 0,
		KwdIf,                // if
		KwdThen,              // then
		KwdElse,              // else
		KwdFor,               // for
		KwdDo,                // do
		KwdFinally,           // finally
		KwdSwitch,            // switch
		KwdCase,              // case
		KwdFunc,              // func
		KwdProc,              // proc
		KwdTrait,             // trait
		KwdImpl,              // impl
		KwdSelf,              // self
		KwdWhere,             // where
		KwdRequires,          // requires
		KwdEnsures,           // ensures
		KwdCatch,             // catch
		KwdLet,               // let
		KwdPub,               // pub
		KwdMut,               // mut
		KwdGlobal,            // global
		KwdUnreachable,       // unreachable
		KwdUndefined,         // undefined
		KwdReturn,            // return
		KwdBreak,             // break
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
		KwdEval,              // eval
		KwdTry,               // try
		KwdDefer,             // defer
		KwdDistinct,          // distinct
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
		LitInteger,           // ( '0' - '9' )+
		LitFloat,             // ( '0' - '9' )+ '.' ( '0' - '9' )+
		LitChar,              // '\'' .* '\''
		LitString,            // '"' .* '"'
		Ident,                // ( 'a' - 'z' | 'A' - 'Z' ) ( 'a' - 'z' | 'A' - 'Z' | '0' - '9' | '_' )*
		Builtin,              // '_' ( 'a' - 'z' | 'A' - 'Z' | '0' - '9' | '_' )+    --- Only if is_std == true
		Wildcard,             // _
		END_OF_SOURCE,
		MAX,
};

const char8* token_name(Token token) noexcept
{
	static constexpr const char8* const TOKEN_NAMES[] = {
		"[Unknown]",
		"if",
		"then",
		"else",
		"for",
		"do",
		"finally",
		"switch",
		"case",
		"func",
		"proc",
		"trait",
		"impl",
		"self",
		"where",
		"requires",
		"ensures",
		"catch",
		"let",
		"pub",
		"mut",
		"global",
		"unreachable",
		"undefined",
		"return",
		"break",
		".",
		"..",
		".[",
		".{",
		"]",
		"[",
		"}",
		"{",
		")",
		"(",
		"eval",
		"try",
		"defer",
		"distinct",
		"~",
		"!",
		"?",
		"...",
		"[...]",
		"[*]",
		"[?]",
		"[]",
		"*",
		"-",
		"+",
		"/",
		"+:",
		"-:",
		"*:",
		"%",
		".&",
		".*",
		"&",
		"|",
		"^",
		"<<",
		">>",
		"&&",
		"||",
		"<",
		">",
		"<=",
		">=",
		"!=",
		"==",
		"=",
		"+=",
		"-=",
		"*=",
		"/=",
		"+:=",
		"-:=",
		"*:=",
		"%=",
		"&=",
		"|=",
		"^=",
		"<<=",
		">>=",
		":",
		",",
		"<-",
		"->",
		"=>",
		"#",
		"LiteralInteger",
		"LiteralFloat",
		"LiteralChar",
		"LiteralString",
		"Identifier",
		"Builtin",
		"_",
		"[END-OF-SOURCE]",
	};

	const u8 ordinal = static_cast<u8>(token);

	if (ordinal < array_count(TOKEN_NAMES))
		return TOKEN_NAMES[ordinal];

	return TOKEN_NAMES[0];
}

static constexpr AttachmentRange<char8, u8> KEYWORDS[] = {
	range::from_literal_string("if",                      static_cast<u8>(Token::KwdIf)),
	range::from_literal_string("then",                    static_cast<u8>(Token::KwdThen)),
	range::from_literal_string("else",                    static_cast<u8>(Token::KwdElse)),
	range::from_literal_string("for",                     static_cast<u8>(Token::KwdFor)),
	range::from_literal_string("do",                      static_cast<u8>(Token::KwdDo)),
	range::from_literal_string("finally",                 static_cast<u8>(Token::KwdFinally)),
	range::from_literal_string("switch",                  static_cast<u8>(Token::KwdSwitch)),
	range::from_literal_string("case",                    static_cast<u8>(Token::KwdCase)),
	range::from_literal_string("eval",                    static_cast<u8>(Token::KwdEval)),
	range::from_literal_string("try",                     static_cast<u8>(Token::KwdTry)),
	range::from_literal_string("catch",                   static_cast<u8>(Token::KwdCatch)),
	range::from_literal_string("defer",                   static_cast<u8>(Token::KwdDefer)),
	range::from_literal_string("func",                    static_cast<u8>(Token::KwdFunc)),
	range::from_literal_string("proc",                    static_cast<u8>(Token::KwdProc)),
	range::from_literal_string("trait",                   static_cast<u8>(Token::KwdTrait)),
	range::from_literal_string("impl",                    static_cast<u8>(Token::KwdImpl)),
	range::from_literal_string("self",                    static_cast<u8>(Token::KwdSelf)),
	range::from_literal_string("where",                   static_cast<u8>(Token::KwdWhere)),
	range::from_literal_string("requires",                static_cast<u8>(Token::KwdRequires)),
	range::from_literal_string("ensures",                 static_cast<u8>(Token::KwdEnsures)),
	range::from_literal_string("pub",                     static_cast<u8>(Token::KwdPub)),
	range::from_literal_string("mut",                     static_cast<u8>(Token::KwdMut)),
	range::from_literal_string("global",                  static_cast<u8>(Token::KwdGlobal)),
	range::from_literal_string("let",                     static_cast<u8>(Token::KwdLet)),
	range::from_literal_string("unreachable",             static_cast<u8>(Token::KwdUnreachable)),
	range::from_literal_string("undefined",               static_cast<u8>(Token::KwdUndefined)),
	range::from_literal_string("return",                  static_cast<u8>(Token::KwdReturn)),
	range::from_literal_string("break",                   static_cast<u8>(Token::KwdBreak)),
	range::from_literal_string("distinct",                static_cast<u8>(Token::KwdDistinct)),
	range::from_literal_string("_integer",                static_cast<u8>(Builtin::Integer)),
	range::from_literal_string("_float",                  static_cast<u8>(Builtin::Float)),
	range::from_literal_string("_type",                   static_cast<u8>(Builtin::Type)),
	range::from_literal_string("_definition",             static_cast<u8>(Builtin::Definition)),
	range::from_literal_string("_type_info",              static_cast<u8>(Builtin::TypeInfo)),
	range::from_literal_string("_typeof",                 static_cast<u8>(Builtin::Typeof)),
	range::from_literal_string("_returntypeof",           static_cast<u8>(Builtin::Returntypeof)),
	range::from_literal_string("_sizeof",                 static_cast<u8>(Builtin::Sizeof)),
	range::from_literal_string("_alignof",                static_cast<u8>(Builtin::Alignof)),
	range::from_literal_string("_strideof",               static_cast<u8>(Builtin::Strideof)),
	range::from_literal_string("_offsetof",               static_cast<u8>(Builtin::Offsetof)),
	range::from_literal_string("_array_countof",          static_cast<u8>(Builtin::ArrayCountof)),
	range::from_literal_string("_nameof",                 static_cast<u8>(Builtin::Nameof)),
	range::from_literal_string("_import",                 static_cast<u8>(Builtin::Import)),
	range::from_literal_string("_create_type_builder",    static_cast<u8>(Builtin::CreateTypeBuilder)),
	range::from_literal_string("_add_type_member",        static_cast<u8>(Builtin::AddTypeMember)),
	range::from_literal_string("_complete_type",          static_cast<u8>(Builtin::CompleteType)),
	range::from_literal_string("_source_id",              static_cast<u8>(Builtin::SourceId)),
	range::from_literal_string("_caller_source_id",       static_cast<u8>(Builtin::CallerSourceId)),
	range::from_literal_string("_definition_typeof",      static_cast<u8>(Builtin::DefinitionTypeof)),
	range::from_literal_string("_foreign_function",       static_cast<u8>(Builtin::ForeignFunctionImport)),
	range::from_literal_string("_compiler_host_os",       static_cast<u8>(Builtin::CompilerHostOs)),
	range::from_literal_string("_compiler_host_arch",     static_cast<u8>(Builtin::CompilerHostArch)),
	range::from_literal_string("_compiler_major_version", static_cast<u8>(Builtin::CompilerMajorVersion)),
	range::from_literal_string("_compiler_minor_version", static_cast<u8>(Builtin::CompilerMinorVersion)),
	range::from_literal_string("_comp_defines_type",      static_cast<u8>(Builtin::CompDefinesType)),
	range::from_literal_string("_comp_defines",           static_cast<u8>(Builtin::CompDefines)),
};

// Operator Description Tuple. Consists of:
//  - `AstTag` with the node type
//  - `AstFlag` with the node flags
//  - `u8` precedence (low to high)
//  - `u8` whether it's right-associative
//  - `u8` is_binary whether it's a binary operator
//         (or unary, no ternary operators anywhere)
struct OperatorDesc
{
	AstTag node_type;

	AstFlag node_flags;

	u8 precedence;

	u8 is_right_to_left: 1;

	u8 is_binary : 1;
};

struct OperatorDescWithSource
{
	OperatorDesc operator_desc;

	SourceId source_id;
};

struct OperatorStack
{
	u32 operand_count;

	u32 operator_top;

	SourceId expression_source_id;

	OperatorDescWithSource operators[64];

	AstBuilderToken operand_tokens[128];
};

static constexpr OperatorDesc UNARY_OPERATOR_DESCS[] = {
	{ AstTag::INVALID,            AstFlag::EMPTY,      10, false, true  }, // ( - Opening Parenthesis
	{ AstTag::UOpEval,            AstFlag::EMPTY,       8, false, false }, // eval
	{ AstTag::UOpTry,             AstFlag::EMPTY,       8, false, false }, // try
	{ AstTag::UOpDefer,           AstFlag::EMPTY,       8, false, false }, // defer
	{ AstTag::UOpDistinct,        AstFlag::EMPTY,       2, false, false }, // distinct
	{ AstTag::UOpBitNot,          AstFlag::EMPTY,       2, false, false }, // ~
	{ AstTag::UOpLogNot,          AstFlag::EMPTY,       2, false, false }, // !
	{ AstTag::UOpTypeOptPtr,      AstFlag::Type_IsMut,  2, false, false }, // ?
	{ AstTag::UOpTypeVarArgs,     AstFlag::EMPTY,       2, false, false }, // ...
	{ AstTag::UOpTypeTailArray,   AstFlag::EMPTY,       2, false, false }, // [...]
	{ AstTag::UOpTypeMultiPtr,    AstFlag::Type_IsMut,  2, false, false }, // [*]
	{ AstTag::UOpTypeOptMultiPtr, AstFlag::Type_IsMut,  2, false, false }, // [?]
	{ AstTag::UOpTypeSlice,       AstFlag::Type_IsMut,  2, false, false }, // []
	{ AstTag::UOpTypePtr,         AstFlag::Type_IsMut,  2, false, false }, // *
	{ AstTag::UOpNegate,          AstFlag::EMPTY,       2, false, false }, // -
	{ AstTag::UOpPos,             AstFlag::EMPTY,       2, false, false }, // +
};

static constexpr OperatorDesc BINARY_OPERATOR_DESCS[] = {
	{ AstTag::OpMul,       AstFlag::EMPTY, 2, true,  true  }, // *
	{ AstTag::OpSub,       AstFlag::EMPTY, 3, true,  true  }, // -
	{ AstTag::OpAdd,       AstFlag::EMPTY, 3, true,  true  }, // +
	{ AstTag::OpDiv,       AstFlag::EMPTY, 2, true,  true  }, // /
	{ AstTag::OpAddTC,     AstFlag::EMPTY, 3, true,  true  }, // +:
	{ AstTag::OpSubTC,     AstFlag::EMPTY, 3, true,  true  }, // -:
	{ AstTag::OpMulTC,     AstFlag::EMPTY, 2, true,  true  }, // *:
	{ AstTag::OpMod,       AstFlag::EMPTY, 2, true,  true  }, // %
	{ AstTag::UOpAddr,     AstFlag::EMPTY, 1, true,  false }, // .&
	{ AstTag::UOpDeref,    AstFlag::EMPTY, 1, true,  false }, // .*
	{ AstTag::OpBitAnd,    AstFlag::EMPTY, 6, true,  true  }, // &
	{ AstTag::OpBitOr,     AstFlag::EMPTY, 6, true,  true  }, // |
	{ AstTag::OpBitXor,    AstFlag::EMPTY, 6, true,  true  }, // ^
	{ AstTag::OpShiftL,    AstFlag::EMPTY, 4, true,  true  }, // <<
	{ AstTag::OpShiftR,    AstFlag::EMPTY, 4, true,  true  }, // >>
	{ AstTag::OpLogAnd,    AstFlag::EMPTY, 7, true,  true  }, // &&
	{ AstTag::OpLogOr,     AstFlag::EMPTY, 7, true,  true  }, // ||
	{ AstTag::OpCmpLT,     AstFlag::EMPTY, 5, true,  true  }, // <
	{ AstTag::OpCmpGT,     AstFlag::EMPTY, 5, true,  true  }, // >
	{ AstTag::OpCmpLE,     AstFlag::EMPTY, 5, true,  true  }, // <=
	{ AstTag::OpCmpGE,     AstFlag::EMPTY, 5, true,  true  }, // >=
	{ AstTag::OpCmpNE,     AstFlag::EMPTY, 5, true,  true  }, // !=
	{ AstTag::OpCmpEQ,     AstFlag::EMPTY, 5, true,  true  }, // ==
	{ AstTag::OpSet,       AstFlag::EMPTY, 9, false, true  }, // =
	{ AstTag::OpSetAdd,    AstFlag::EMPTY, 9, false, true  }, // +=
	{ AstTag::OpSetSub,    AstFlag::EMPTY, 9, false, true  }, // -=
	{ AstTag::OpSetMul,    AstFlag::EMPTY, 9, false, true  }, // *=
	{ AstTag::OpSetDiv,    AstFlag::EMPTY, 9, false, true  }, // /=
	{ AstTag::OpSetAddTC,  AstFlag::EMPTY, 9, false, true  }, // +:=
	{ AstTag::OpSetSubTC,  AstFlag::EMPTY, 9, false, true  }, // -:=
	{ AstTag::OpSetMulTC,  AstFlag::EMPTY, 9, false, true  }, // *:=
	{ AstTag::OpSetMod,    AstFlag::EMPTY, 9, false, true  }, // %=
	{ AstTag::OpSetBitAnd, AstFlag::EMPTY, 9, false, true  }, // &=
	{ AstTag::OpSetBitOr,  AstFlag::EMPTY, 9, false, true  }, // |=
	{ AstTag::OpSetBitXor, AstFlag::EMPTY, 9, false, true  }, // ^=
	{ AstTag::OpSetShiftL, AstFlag::EMPTY, 9, false, true  }, // <<=
	{ AstTag::OpSetShiftR, AstFlag::EMPTY, 9, false, true  }, // >>=
};

struct alignas(4) SmallToken
{
	Token kind;

	u8 size;

	u16 offset_from_prev;
};

struct LargeToken
{
	Token kind;

	u8 zero;

	u16 size;

	u32 offset_from_prev;
};

struct SourcedToken
{
	Token tag;

	u16 size;

	const char8* begin;
};

struct LitStringInfo
{
	CoreId begin;

	u32 size;
};




static bool is_whitespace(char8 c) noexcept
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static bool is_alphabetic_char(char8 c) noexcept
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool is_numeric_char(char8 c) noexcept
{
	return c >= '0' && c <= '9';
}

static bool is_identifier_continuation_char(char8 c) noexcept
{
	return is_alphabetic_char(c) || is_numeric_char(c) || c == '_';
}

static s8 hex_char_value(char8 c) noexcept
{
	if (c >= 'a' && c <= 'f')
		return 10 + c - 'a';
	else if (c >= 'A' && c <= 'F')
		return 10 + c - 'A';
	else if (c >= '0' && c <= '9')
		return c - '0';
	else
		return -1;
}



NORETURN static void parse_error_fatal(CoreData* core, SourceId source_id, CompileError error) noexcept
{
	if (!core->parser.suppress_errors)
		(void) record_error(core, source_id, error);

	longjmp(*static_cast<jmp_buf*>(core->parser.error_jump_buffer), 1);
}

static void parse_error_continuable(CoreData* core, SourceId source_id, CompileError error) noexcept
{
	if (!core->parser.suppress_errors)
		(void) record_error(core, source_id, error);

	core->parser.has_errors = true;
}



static SourceId source_id_at(CoreData* core, const char8* curr) noexcept
{
	ASSERT_OR_IGNORE(curr >= core->parser.begin);

	ASSERT_OR_IGNORE(curr <= core->parser.end);

	return static_cast<SourceId>(core->parser.source_id_base + curr - core->parser.begin);
}

static SourceId token_source(CoreData* core, SourcedToken token) noexcept
{
	return source_id_at(core, token.begin);
}

static IdentifierId token_identifier(CoreData* core, SourcedToken token, CompileError mismatch_error) noexcept
{
	if (token.tag != Token::Ident)
		parse_error_fatal(core, token_source(core, token), mismatch_error);

	u8 attachment;

	const IdentifierId identifier_id = id_and_attachment_from_identifier(core, Range{ token.begin, token.size }, &attachment);

	if (attachment != 0)
		parse_error_fatal(core, token_source(core, token), mismatch_error);

	return identifier_id;
}



/*
struct alignas(32) ShuffleFilter
{
	u8 elements[32];
};

template<u64 N>
static constexpr ShuffleFilter make_shuffle_filter(const char8 (&matches)[N])
{
	ShuffleFilter filter{};

	for (u64 i = 0; i != N - 1; ++i)
	{
		const u8 index = matches[i] & 0xF;

		const u8 bit_index = matches[i] >> 4;

		const u8 bit = static_cast<u8>(1 << bit_index);

		filter.elements[index] |= bit;
		filter.elements[index + 16] |= bit;
	}

	return filter;
}

__forceinline static u64 ymm_match_exact(__m256i bytes_lo, __m256i bytes_hi, u8 to_match) noexcept
{
	const __m256i all_to_match = _mm256_set1_epi8(to_match);

	const __m256i mask_lo = _mm256_cmpeq_epi8(bytes_lo, all_to_match);
	const u64 matches_lo = static_cast<u32>(_mm256_movemask_epi8(mask_lo));

	const __m256i mask_hi = _mm256_cmpeq_epi8(bytes_hi, all_to_match);
	const u64 matches_hi = static_cast<u32>(_mm256_movemask_epi8(mask_hi));

	return matches_lo | (matches_hi << 32);
}

__forceinline static u64 ymm_match_filter(__m256i bytes_lo, __m256i bytes_hi, __m256i nibble_bits_lo, __m256i nibble_bits_hi, __m256i filter) noexcept
{
	const __m256i mask_lo = _mm256_cmpeq_epi8(nibble_bits_lo, _mm256_and_si256(nibble_bits_lo, _mm256_shuffle_epi8(filter, bytes_lo)));
	const u64 matches_lo = static_cast<u32>(_mm256_movemask_epi8(mask_lo));

	const __m256i mask_hi = _mm256_cmpeq_epi8(nibble_bits_hi, _mm256_and_si256(nibble_bits_hi, _mm256_shuffle_epi8(filter, bytes_hi)));
	const u64 matches_hi = static_cast<u32>(_mm256_movemask_epi8(mask_hi));

	return matches_lo | (matches_hi << 32);
}

static void tokenize_ymm(CoreData* core, const char8* begin, const char8* end) noexcept
{
	// 94 valid chars (<' ' 0x20>..<'~' 0x7E>)
	// Map to 0..94
	// "Operators" in lower 32 (17 entries):
	//     <'!' 0x21>
	//     <'#' 0x23>
	//     <'%' 0x25>
	//     <'&' 0x26>
	//     <'(' 0x28>
	//     <')' 0x29>
	//     <'*' 0x2A>
	//     <'+' 0x2B>
	//     <',' 0x2C>
	//     <'-' 0x2D>
	//     <'.' 0x2E>
	//     <'/' 0x2F>
	//     <':' 0x3A>
	//     <'<' 0x3C>
	//     <'=' 0x3D>
	//     <'>' 0x3E>
	//     <'?' 0x3F>
	// "Operators" in upper 63 (7 entries)
	//     <'[' 0x5B>
	//     <']' 0x5D>
	//     <'^' 0x5E>
	//     <'{' 0x7B>
	//     <'|' 0x7C>
	//     <'}' 0x7D>
	//     <'~' 0x7E>
	// Identifier / Keyword / Integer / Float-Start (10 + 26 + 26 + 1 = 63 entries)
	//     <'0' 0x30>
	//     ...
	//     <'9' 0x39>
	//     <'A' 0x41>
	//     ...
	//     <'Z' 0x5A>
	//     <'_' 0x5F>
	//     <'a' 0x61>
	//     ...
	//     <'z' 0x7A>
	// In total: 17 + 7 + 63 = 87 entries

	// AVX2: 16 chars checkable per operation (one lane)
	// ceil(87 / 16) = 6

	static constexpr ShuffleFilter OPERATOR_FILTER = make_shuffle_filter("!#%&()*+,-./:<=>?[]^{|}~");

	static constexpr ShuffleFilter ALPHABETIC_FILTER = make_shuffle_filter("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz");

	static constexpr ShuffleFilter NUMERIC_FILTER = make_shuffle_filter("0123456789");
	
	static constexpr ShuffleFilter WHILTESPACE_FILTER = make_shuffle_filter(" \t\r\n");

	static constexpr ShuffleFilter BEFORE_EQUALS_FILTER = make_shuffle_filter("%&*+-/<=>^|");

	static constexpr ShuffleFilter AFTER_DOT_FILTER = make_shuffle_filter("&*.[{");

	const __m256i operator_filter = _mm256_load_si256(reinterpret_cast<const __m256i*>(&OPERATOR_FILTER));
	
	const __m256i alphabetic_filter = _mm256_load_si256(reinterpret_cast<const __m256i*>(&ALPHABETIC_FILTER));

	const __m256i numeric_filter = _mm256_load_si256(reinterpret_cast<const __m256i*>(&NUMERIC_FILTER));

	const __m256i whiltespace_filter = _mm256_load_si256(reinterpret_cast<const __m256i*>(&WHILTESPACE_FILTER));

	const __m256i before_equals_filter = _mm256_load_si256(reinterpret_cast<const __m256i*>(&BEFORE_EQUALS_FILTER));

	const __m256i after_dot_filter = _mm256_load_si256(reinterpret_cast<const __m256i*>(&AFTER_DOT_FILTER));

	const __m256i all_ones = _mm256_set1_epi8(1);

	const __m256i all_upper_nibbles = _mm256_set1_epi8(static_cast<char8>(0xF0));

	const __m256i* curr = reinterpret_cast<const __m256i*>(begin);

	u64 prev_operator_matches = 0;
	u64 prev_alphabetic_matches = 0;
	u64 prev_numeric_matches = 0;
	u64 prev_whitespace_matches = ~static_cast<u64>(0);
	
	while (true)
	{
		const __m256i bytes_lo = _mm256_load_si256(curr);
		const __m256i bytes_hi = _mm256_load_si256(curr + 1);

		const u64 null_matches = ymm_match_exact(bytes_lo, bytes_hi, '\0');

		const u64 underscore_matches = ymm_match_exact(bytes_lo, bytes_hi, '_');

		const u64 newline_matches = ymm_match_exact(bytes_lo, bytes_hi, '\n');

		const u64 equals_matches = ymm_match_exact(bytes_lo, bytes_hi, '=');

		const u64 dot_matches = ymm_match_exact(bytes_lo, bytes_hi, '.');

		const __m256i nibble_bits_lo = _mm256_sllv_epi64(all_ones, _mm256_srli_epi64(_mm256_and_si256(bytes_lo, all_upper_nibbles), 4));
		const __m256i nibble_bits_hi = _mm256_sllv_epi64(all_ones, _mm256_srli_epi64(_mm256_and_si256(bytes_hi, all_upper_nibbles), 4));

		const u64 operator_matches = ymm_match_filter(bytes_lo, bytes_hi, nibble_bits_lo, nibble_bits_hi, operator_filter);

		const u64 alphabetic_matches = ymm_match_filter(bytes_lo, bytes_hi, nibble_bits_lo, nibble_bits_hi, alphabetic_filter);

		const u64 numeric_matches = ymm_match_filter(bytes_lo, bytes_hi, nibble_bits_lo, nibble_bits_hi, numeric_filter);

		const u64 whitespace_matches = ymm_match_filter(bytes_lo, bytes_hi, nibble_bits_lo, nibble_bits_hi, whiltespace_filter);

		const u64 before_equals_matches = ymm_match_filter(bytes_lo, bytes_hi, nibble_bits_lo, nibble_bits_hi, before_equals_filter);

		const u64 after_dot_matches = ymm_match_filter(bytes_lo, bytes_hi, nibble_bits_lo, nibble_bits_hi, after_dot_filter);

		// ### Operators ###
		//
		// An operator character is a begin character if ...
		// It is one of '!#%()+,-?]^}~'
		// :<=>
		// It is '/' and p0 was not '*' and a begin            => block comment begin
		// It is '/' and p0 was not '/' and a begin            => line comment begin
		// It is '*' and p0 was not './' and a begin           => block comment end
		// It is '.[{' and p0 was not '.' and a begin
		// It is '&' and p0 was not '&' and a begin
		// It is '|' and p0 was not '|' and a begin
		// It is '<' and p0 was not '<' and a begin
		// It is '>' and p0 was not '>' and a begin
		// It is ':' and p0 was not '*+-' and a begin
		// It is '=' and p0 was not '!%&*+-/<=>^|' and a begin
		//           and p0 was not '<' and p1 was not '<' and a begin
		//           and p0 was not '>' and p1 was not '>' and a begin
		//           and p0 was not ':' and p1 was not '*+-' and a begin
		//
		// => 8 exact classifiers for:
		//      - '*./&|<>:'      (Replacing `&&` and `||` with `and` and `or` respectively would reduce this to six)
		//    Alternatively, remove need for '&|<>' by making them a group and
		//    checking whether consecutive characters are equal, leading to 4
		//    exact specifiers for '*./:' and a group specifier for '&|<>'.
		//    However, this would potentially make `<<=` and `>>=` tricky.
		//
		// => 4 group classifiers for:
		//      - '!#%()+,-?]^}~' (Always leading)
		//      - '.[{'           (Not leading after leading dot)
		//      - '!%&*+-/<=>^|'  ('=' not leading after leading)
		//      - '*+-'           ('=' not leading after ':' and leading)
		//
		//
		//
		// Alphanumeric-or-underscore is a begin after non-alphanumeric-or-underscore
		//
		// ### Keywords ###
		// if
		// then
		// else
		// for
		// do
		// finally
		// switch
		// case
		// func
		// proc
		// trait
		// impl
		// self
		// where
		// requires
		// ensures
		// catch
		// let
		// pub
		// mut
		// global
		// unreachable
		// undefined
		// return
		// break
		// eval
		// try
		// defer
		// distinct
		//
		// TODO: Character literals and escapes
		// TODO: String literals and escapes
		// TODO: Comments

		if (null_matches != 0)
		{
			const u8 first_null_index = count_trailing_zeros_assume_one(null_matches);

			const char8* const implied_end = reinterpret_cast<const char8*>(curr) + first_null_index;

			if (implied_end != end)
				parse_error_fatal(core, source_id_at(core, implied_end), CompileError::LexNullCharacter);

			break;
		}

		curr += 2;
	}
};
*/



static const char8* skip_block_comment(CoreData* core, const char8* curr) noexcept
{
	const char8* const comment_begin = curr;;

	curr += 2;

	u32 comment_nesting = 1;

	while (comment_nesting != 0)
	{
		const char8 c = *curr;

		if (c == '/')
		{
			if (curr[1] == '*')
			{
				curr += 2;

				comment_nesting += 1;
			}
			else
			{
				curr += 1;
			}
		}
		else if (c == '*')
		{
			if (curr[1] == '/')
			{
				curr += 2;

				comment_nesting -= 1;
			}
			else
			{
				curr += 1;
			}
		}
		else if (c == '\0')
		{
			CompileError error;
			u32 offset;

			if (curr == core->parser.end)
			{
				error = CompileError::LexCommentMismatchedBegin;
				offset = static_cast<u32>(comment_begin - core->parser.begin);
			}
			else
			{
				error = CompileError::LexNullCharacter;
				offset = static_cast<u32>(curr - core->parser.begin);
			}

			parse_error_fatal(core, static_cast<SourceId>(core->parser.source_id_base + offset), error);
		}
		else
		{
			curr += 1;
		}
	}

	return curr;
}

static const char8* skip_whitespace(CoreData* core, const char8* curr) noexcept
{
	while (true)
	{
		while (is_whitespace(*curr))
			curr += 1;

		if (*curr == '/')
		{
			if (curr[1] == '/')
			{
				curr += 2;

				while (*curr != '\n' && *curr != '\0')
					curr += 1;
			}
			else if (curr[1] == '*')
			{
				curr = skip_block_comment(core, curr);
			}
			else
			{
				break;
			}
		}
		else
		{
			break;
		}
	}

	return curr;
}

static const char8* push_token(CoreData* core, const char8* curr, const char8* prev_token_end, const char8* token_begin, Token tag) noexcept
{
	const u64 size = curr - token_begin;

	const u64 offset_from_prev = token_begin - prev_token_end;

	if (size <= UINT8_MAX && offset_from_prev <= UINT16_MAX)
	{
		SmallToken* const dst = static_cast<SmallToken*>(core->parser.tokens.reserve_exact(sizeof(SmallToken)));

		dst->kind = tag;
		dst->size = static_cast<u8>(size);
		dst->offset_from_prev = static_cast<u16>(offset_from_prev);
	}
	else if (size <= UINT16_MAX)
	{
		LargeToken* const dst = static_cast<LargeToken*>(core->parser.tokens.reserve_exact(sizeof(LargeToken)));

		dst->kind = tag;
		dst->zero = 0;
		dst->size = static_cast<u16>(size);
		dst->offset_from_prev = static_cast<u32>(offset_from_prev);
	}
	else
	{
		// Note that the offset from the previous token always fits into a
		// `LargeToken`, since the maximum source size is itself `UINT32_MAX`.

		// TODO: Error Code for oversized token.
		parse_error_fatal(core, static_cast<SourceId>(core->parser.source_id_base + token_begin - core->parser.begin), CompileError::INVALID);
	}

	return curr;
}

static const char8* scan_identifier_token(CoreData* core, const char8* curr, const char8* prev_token_end, Token tag) noexcept
{
	const char8* const token_begin = curr;

	curr += 1;

	const __m256i underscore = _mm256_set1_epi8('_');

	const __m256i midpoint = _mm256_set1_epi8(63);

	const __m256i alphabetic_case_ignore_bit = _mm256_set1_epi8(0x20);

	const __m256i alphabetic_hi = _mm256_set1_epi8('Z');

	const __m256i numeric_lo = _mm256_set1_epi8('0' - 1);

	const __m256i numeric_hi = _mm256_set1_epi8('9' + 1);

	while (true)
	{
		const __m256i bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(curr));

		const __m256i above_midpoint = _mm256_cmpgt_epi8(bytes, midpoint);

		// Adjust bytes that could be alphabetic by subtracting if they are in
		// the upper half of ascii (i.e., can be an alphabetic character) and
		// ignoring their case by masking them with ~0x20.
		const __m256i adjusted_bytes = _mm256_andnot_si256(alphabetic_case_ignore_bit, _mm256_add_epi8(bytes, above_midpoint));

		const __m256i alphabetic_if_above_midpoint = _mm256_cmpgt_epi8(alphabetic_hi, adjusted_bytes);

		const __m256i is_alphabetic = _mm256_and_si256(above_midpoint, alphabetic_if_above_midpoint);

		const __m256i is_numeric = _mm256_and_si256(_mm256_cmpgt_epi8(bytes, numeric_lo), _mm256_cmpgt_epi8(numeric_hi, bytes));

		const __m256i is_underscore = _mm256_cmpeq_epi8(bytes, underscore);

		const __m256i is_identifier_token = _mm256_or_si256(is_underscore, _mm256_or_si256(is_numeric, is_alphabetic));

		const u32 mask = static_cast<u32>(_mm256_movemask_epi8(is_identifier_token));

		if (mask != UINT32_MAX)
		{
			curr += count_trailing_ones_assume_zero(mask);

			break;
		}

		curr += sizeof(__m256i);
	}

	if (tag == Token::LitInteger && curr[0] == '.' && curr[1] != '.')
	{
		tag = Token::LitFloat;

		curr += 1;

		while (*curr >= '0' && *curr <= '9')
			curr += 1;

		if (*curr == 'e')
		{
			curr += 1;

			if (*curr == '+' || *curr == '-')
				curr += 1;

			while (*curr >= '0' && *curr <= '9')
				curr += 1;
		}
	}

	return push_token(core, curr, prev_token_end, token_begin, tag);
}

static const char8* scan_char_or_string_token(CoreData* core, const char8* curr, const char8* prev_token_end, char8 delimiter) noexcept
{
	ASSERT_OR_IGNORE(delimiter == '\'' || delimiter == '"');

	const char8* const token_begin = curr;

	curr += 1;

	bool is_escaped = false;

	while (true)
	{
		const char8 c = *curr;

		bool next_is_escaped = false;

		if (c == delimiter && !is_escaped)
		{
			break;
		}
		else if (c == '\\' && !is_escaped)
		{
			next_is_escaped = true;
		}
		else if (c == '\r' || c == '\n')
		{
			parse_error_fatal(core, source_id_at(core, token_begin), CompileError::LexCharacterExpectedEnd);
		}
		else if (c == '\0')
		{
			const CompileError error = curr == core->parser.end
				? CompileError::LexCharacterExpectedEnd
				: CompileError::LexNullCharacter;

			parse_error_fatal(core, source_id_at(core, token_begin), error);
		}

		curr += 1;

		is_escaped = next_is_escaped;
	}

	curr += 1;

	return push_token(core, curr, prev_token_end, token_begin, delimiter == '\'' ? Token::LitChar : Token::LitString);
}

LOPHUS_FORCEINLINE static const char8* tokenize_single(CoreData* core, const char8* curr, const char8* prev_token_end) noexcept
{
	const char8 first = curr[0];
	const char8 second = curr[1];

	switch (first)
	{
	case 'a': case 'b': case 'c': case 'd': case 'e': case 'f': case 'g': case 'h':
	case 'i': case 'j': case 'k': case 'l': case 'm': case 'n': case 'o': case 'p':
	case 'q': case 'r': case 's': case 't': case 'u': case 'v': case 'w': case 'x':
	case 'y': case 'z':
	case 'A': case 'B': case 'C': case 'D': case 'E': case 'F': case 'G': case 'H':
	case 'I': case 'J': case 'K': case 'L': case 'M': case 'N': case 'O': case 'P':
	case 'Q': case 'R': case 'S': case 'T': case 'U': case 'V': case 'W': case 'X':
	case 'Y': case 'Z':
		return scan_identifier_token(core, curr, prev_token_end, Token::Ident);

	// fallthrough

	case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7':
	case '8': case '9':
		return scan_identifier_token(core, curr, prev_token_end, Token::LitInteger);

	case '\'':
	case '"':
		return scan_char_or_string_token(core, curr, prev_token_end, first);

	case '_':
		if (is_identifier_continuation_char(second))
		{
			if (!core->parser.is_std)
				parse_error_fatal(core, source_id_at(core, curr), CompileError::LexIdentifierInitialUnderscore);

			return scan_identifier_token(core, curr, prev_token_end, Token::Builtin);
		}
		else
		{
			return push_token(core, curr + 1, prev_token_end, curr, Token::Wildcard);
		}

	case '+':
		if (second == '=')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpSetAdd);
		}
		else if (second == ':')
		{
			if (curr[2] == '=')
				return push_token(core, curr + 3, prev_token_end, curr, Token::OpSetAddTC);
			else
				return push_token(core, curr + 2, prev_token_end, curr, Token::OpAddTC);
		}
		else
		{
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpAdd);
		}

	case '-':
		if (second == '>')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::ThinArrowR);
		}
		else if (second == ':')
		{
			if (curr[2] == '=')
				return push_token(core, curr + 3, prev_token_end, curr, Token::OpSetSubTC);
			else
				return push_token(core, curr + 2, prev_token_end, curr, Token::OpSubTC);
		}
		else if (second == '=')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpSetSub);
		}
		else
		{
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpSub);
		}

	case '*':
		if (second == '=')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpSetMul);
		}
		else if (second == ':')
		{
			if (curr[2] == '=')
				return push_token(core, curr + 3, prev_token_end, curr, Token::OpSetMulTC);
			else
				return push_token(core, curr + 2, prev_token_end, curr, Token::OpMulTC);
		}
		else if (second == '/')
		{
			parse_error_fatal(core, source_id_at(core, curr), CompileError::LexCommentMismatchedEnd);
		}
		else
		{
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpMulOrTypPtr);
		}

	case '/':
		if (second == '=')
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpSetDiv);
		else
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpDiv);

	case '%':
		if (second == '=')
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpSetMod);
		else
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpMod);

	case '&':
		if (second == '&')
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpLogAnd);
		else if (second == '=')
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpSetAnd);
		else
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpAnd);

	case '|':
		if (second == '|')
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpLogOr);
		else if (second == '=')
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpSetOr);
		else
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpOr);

	case '^':
		if (second == '=')
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpSetXor);
		else
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpXor);

	case '<':
		if (second == '<')
		{
			if (curr[2] == '=')
				return push_token(core, curr + 3, prev_token_end, curr, Token::OpSetShl);
			else
				return push_token(core, curr + 2, prev_token_end, curr, Token::OpShl);
		}
		else if (second == '=')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpLe);
		}
		else if (second == '-')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::ThinArrowL);
		}
		else
		{
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpLt);
		}

	case '>':
		if (second == '>')
		{
			if (curr[2] == '=')
				return push_token(core, curr + 3, prev_token_end, curr, Token::OpSetShr);
			else
				return push_token(core, curr + 2, prev_token_end, curr, Token::OpShr);
		}
		else if (second == '=')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpGe);
		}
		else
		{
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpGt);
		}

	case '.':
		if (second == '.')
		{
			if (curr[2] == '.')
				return push_token(core, curr + 3, prev_token_end, curr, Token::TypVar);
			else
				return push_token(core, curr + 2, prev_token_end, curr, Token::DoubleDot);
		}
		else if (second == '*')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::UOpDeref);
		}
		else if (second == '[')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::ArrayInitializer);
		}
		else if (second == '{')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::CompositeInitializer);
		}
		else if (second == '&')
		{
			return push_token(core, curr + 2, prev_token_end, curr, Token::UOpAddr);
		}
		else
		{
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpMemberOrRef);
		}

	case '!':
		if (second == '=')
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpNe);
		else
			return push_token(core, curr + 1, prev_token_end, curr, Token::UOpLogNot);

	case '=':
		if (second == '=')
			return push_token(core, curr + 2, prev_token_end, curr, Token::OpEq);
		else if (second == '>')
			return push_token(core, curr + 2, prev_token_end, curr, Token::WideArrowR);
		else
			return push_token(core, curr + 1, prev_token_end, curr, Token::OpSet);

	case '~':
		return push_token(core, curr + 1, prev_token_end, curr, Token::UOpNot);

	case '?':
		return push_token(core, curr + 1, prev_token_end, curr, Token::TypOptPtr);

	case ':':
		return push_token(core, curr + 1, prev_token_end, curr, Token::Colon);

	case ',':
		return push_token(core, curr + 1, prev_token_end, curr, Token::Comma);

	case '#':
		return push_token(core, curr + 1, prev_token_end, curr, Token::Pragma);

	case '[':
		if (second == '.' && curr[2] == '.' && curr[3] == '.' && curr[4] == ']')
			return push_token(core, curr + 5, prev_token_end, curr, Token::TypTailArray);
		else if (second == '*' && curr[2] == ']')
			return push_token(core, curr + 3, prev_token_end, curr, Token::TypMultiPtr);
		else if (second == '?' && curr[2] == ']')
			return push_token(core, curr + 3, prev_token_end, curr, Token::TypOptMultiPtr);
		else if (second == ']')
			return push_token(core, curr + 2, prev_token_end, curr, Token::TypSlice);
		else
			return push_token(core, curr + 1, prev_token_end, curr, Token::BracketL);

	case ']':
		return push_token(core, curr + 1, prev_token_end, curr, Token::BracketR);

	case '{':
		return push_token(core, curr + 1, prev_token_end, curr, Token::CurlyL);

	case '}':
		return push_token(core, curr + 1, prev_token_end, curr, Token::CurlyR);

	case '(':
		return push_token(core, curr + 1, prev_token_end, curr, Token::ParenL);

	case ')':
		return push_token(core, curr + 1, prev_token_end, curr, Token::ParenR);

	case '\0':
		if (curr != core->parser.end)
			parse_error_fatal(core, source_id_at(core, curr), CompileError::LexNullCharacter);

		(void) push_token(core, curr + 1, prev_token_end, curr, Token::END_OF_SOURCE);

		return nullptr;

	default:
		parse_error_fatal(core, source_id_at(core, curr), CompileError::LexUnexpectedCharacter);
	}
}

static void tokenize(CoreData* core, const char8* begin) noexcept
{
	const char8* curr = begin;

	const char8* prev_token_end = begin;

	do
	{
		curr = skip_whitespace(core, curr);

		curr = tokenize_single(core, curr, prev_token_end);

		prev_token_end = curr;
	}
	while (curr != nullptr);
}



static u32 utf8_surrogate(CoreData* core, const char8* curr) noexcept
{
	const char8 surrogate = *curr;

	if ((surrogate & 0xC0) != 0x80)
		parse_error_fatal(core, source_id_at(core, curr), CompileError::LexCharacterBadSurrogateCodeUnit);

	return surrogate & 0x3F;
}

static const char8* utf8_char(CoreData* core, const char8* curr, u32* out) noexcept
{
	const char8 first = *curr;

	if ((first & 0x80) == 0)
	{
		*out = first;

		return curr + 1;
	}
	else if ((first & 0xE0) == 0xC0)
	{
		const u32 v1 = utf8_surrogate(core, curr + 1);

		*out = (static_cast<u32>(first & 0x1F) << 6) | v1;

		return curr + 2;
	}
	else if ((first & 0xF0) == 0xE0)
	{
		const u32 v1 = utf8_surrogate(core, curr + 1);
		const u32 v2 = utf8_surrogate(core, curr + 2);

		*out = (static_cast<u32>(first & 0x0F) << 12) | (v1 << 6) | v2;

		return curr + 3;
	}
	else if ((first & 0xF8) == 0xF0)
	{
		const u32 v1 = utf8_surrogate(core, curr + 1);
		const u32 v2 = utf8_surrogate(core, curr + 2);
		const u32 v3 = utf8_surrogate(core, curr + 3);

		*out = (static_cast<u32>(first & 0x07) << 18) | (v1 << 12) | (v2 << 6) | v3;

		return curr + 4;
	}
	else
	{
		parse_error_fatal(core, source_id_at(core, curr), CompileError::LexCharacterBadLeadCodeUnit);
	}
}

static const char8* escape_char(CoreData* core, const char8* curr, u32* out) noexcept
{
	ASSERT_OR_IGNORE(*curr == '\\');

	const char8* const begin = curr;

	switch (curr[1])
	{
	case 'x':
	{
		curr += 2;

		const s8 hi = hex_char_value(curr[0]);

		if (hi < 0)
			parse_error_fatal(core, source_id_at(core, curr), CompileError::LexCharacterEscapeSequenceLowerXBadChar);

		const s8 lo = hex_char_value(curr[1]);

		if (lo < 0)
			parse_error_fatal(core, source_id_at(core, curr + 1), CompileError::LexCharacterEscapeSequenceLowerXBadChar);

		*out = lo + hi * 16;

		return curr + 2;
	}

	case 'X':
	{
		curr += 2;

		u32 codepoint = 0;

		for (u32 i = 0; i != 6; ++i)
		{
			const s8 char_value = hex_char_value(*curr);

			if (char_value < 0)
				parse_error_fatal(core, source_id_at(core, curr), CompileError::LexCharacterEscapeSequenceUpperXInvalidChar);

			codepoint = codepoint * 16 + char_value;

			curr += 1;
		}

		if (codepoint > 0x10FFFF)
			parse_error_fatal(core, source_id_at(core, begin), CompileError::LexCharacterEscapeSequenceUpperXCodepointTooLarge);

		*out = codepoint;

		return curr;
	}

	case 'u':
	{
		curr += 2;

		u32 codepoint = 0;

		for (u32 i = 0; i != 4; ++i)
		{
			const char8 c = curr[i + 2];

			if (c < '0' || c > '9')
				parse_error_fatal(core, source_id_at(core, curr), CompileError::LexCharacterEscapeSequenceUInvalidChar);

			codepoint = codepoint * 10 + c - '0';

			curr += 1;
		}

		*out = codepoint;

		return curr;
	}

	case '\\':
	case '\'':
	case '"':
	{
		*out = static_cast<u32>(*curr);

		return curr + 2;
	}

	case '0':
	{
		*out = '\0';

		return curr + 2;
	}

	case 'a':
	{
		*out = '\a';

		return curr + 2;
	}

	case 'b':
	{
		*out = '\b';

		return curr + 2;
	}

	case 'f':
	{
		*out = '\f';

		return curr + 2;
	}

	case 'n':
	{
		*out = '\n';

		return curr + 2;
	}

	case 'r':
	{
		*out = '\r';

		return curr + 2;
	}

	case 't':
	{
		*out = '\t';

		return curr + 2;
	}

	case 'v':
	{
		*out = '\v';

		return curr + 2;
	}

	default:
		parse_error_fatal(core, source_id_at(core, curr), CompileError::LexCharacterEscapeSequenceUnknown);
	}
}

static void string_push_buffer(CoreData* core, const char8* copy_begin, u64 size) noexcept
{
	void* const dst = temp_stack_alloc(core, size, 1);

	memcpy(dst, copy_begin, size);
}

static LitStringInfo token_lit_string_value(CoreData* core, SourcedToken token) noexcept
{
	ASSERT_OR_IGNORE(*token.begin == '"');

	const char8* curr = token.begin + 1;

	const char8* copy_begin = curr;

	const u64 mark = temp_stack_mark(core);

	char8* const buffer_begin = static_cast<char8*>(temp_stack_alloc(core, 0, 1));

	while (*curr != '"')
	{
		if (*curr == '\\')
		{
			string_push_buffer(core, copy_begin, curr - copy_begin);

			u32 codepoint;

			curr = escape_char(core, curr, &codepoint);

			if (codepoint <= 0x7F)
			{
				const char8 codeunits[1] = {
					static_cast<char8>(codepoint)
				};
		
				string_push_buffer(core, codeunits, sizeof(codeunits));
			}
			else if (codepoint <= 0x7FF)
			{
				char8 codeunits[2] = {
					static_cast<char8>((codepoint >> 6) | 0xC0),
					static_cast<char8>((codepoint & 0x3F) | 0x80)
				};

				string_push_buffer(core, codeunits, sizeof(codeunits));
			}
			else if (codepoint == 0x10000)
			{
				char8 codeunits[3] = {
					static_cast<char8>((codepoint >> 12) | 0xE0),
					static_cast<char8>(((codepoint >> 6) & 0x3F) | 0x80),
					static_cast<char8>((codepoint & 0x3F) | 0x80)
				};

				string_push_buffer(core, codeunits, sizeof(codeunits));
			}
			else
			{
				ASSERT_OR_IGNORE(codepoint <= 0x10FFFF);

				char8 codeunits[4] = {
					static_cast<char8>((codepoint >> 12) | 0xF0),
					static_cast<char8>(((codepoint >> 12) & 0x3F) | 0x80),
					static_cast<char8>(((codepoint >> 6) & 0x3F) | 0x80),
					static_cast<char8>((codepoint & 0x3F) | 0x80)
				};

				string_push_buffer(core, codeunits, sizeof(codeunits));
			}

			copy_begin = curr;
		}
		else if (*curr == '\n' || *curr == '\0')
		{
			const CompileError error = *curr == '\n'
				?  CompileError::LexStringCrossesNewline
				: curr == core->parser.end
				? CompileError::LexStringMissingEnd
				: CompileError::LexNullCharacter;

			parse_error_fatal(core, token_source(core, token), error);
		}
		else
		{
			curr += 1;
		}
	}

	if (is_identifier_continuation_char(curr[1]))
		parse_error_fatal(core, token_source(core, token), CompileError::INVALID); // TODO: Error Code.

	string_push_buffer(core, copy_begin, curr - copy_begin);

	char8* const buffer_end = static_cast<char8*>(temp_stack_alloc(core, 0, 1));

	const u64 buffer_size = buffer_end - buffer_begin;

	if (buffer_size > MAX_STRING_LITERAL_BYTES)
		parse_error_fatal(core, token_source(core, token), CompileError::LexStringTooLong);

	const Maybe<void*> allocation = comp_heap_alloc(core, buffer_size, 1);

	if (is_none(allocation))
		TODO("Implement GC traversal.");

	memcpy(get(allocation), buffer_begin, buffer_size);

	temp_stack_release(core, mark);

	LitStringInfo info{};
	info.begin = core_id_from_address(core, get(allocation));
	info.size = static_cast<u32>(buffer_size);

	return info;
}

static u32 token_lit_char_value(CoreData* core, SourcedToken token) noexcept
{
	ASSERT_OR_IGNORE(*token.begin == '\'');

	const char8* curr = token.begin + 1;

	u32 codepoint;

	curr = *curr == '\\'
		? escape_char(core, curr, &codepoint)
		: utf8_char(core, curr, &codepoint);

	if (*curr != '\'')
		parse_error_fatal(core, source_id_at(core, curr), CompileError::LexCharacterExpectedEnd);

	ASSERT_OR_IGNORE(curr + 1 == token.begin + token.size);

	return codepoint;
}

static CompIntegerValue token_lit_integer_value(CoreData* core, SourcedToken token) noexcept
{
	const char8* curr = token.begin;

	CompIntegerValue integer_value = comp_integer_from_u64(0);

	if (token.size > 1)
	{
		const char base = curr[1];

		if (base == 'b')
		{
			curr += 2;

			while (*curr == '0' || *curr == '1')
			{
				integer_value = comp_integer_add(comp_integer_mul(integer_value, comp_integer_from_u64(2)), comp_integer_from_u64(*curr - '0'));

				curr += 1;
			}
		}
		else if (base == 'o')
		{
			curr += 2;

			while (*curr >= '0' && *curr <= '7')
			{
				integer_value = comp_integer_add(comp_integer_mul(integer_value, comp_integer_from_u64(8)), comp_integer_from_u64(*curr - '0'));

				curr += 1;
			}
		}
		else if (base == 'x')
		{
			curr += 2;

			while (true)
			{
				const s8 hex = hex_char_value(*curr);

				if (hex < 0)
					break;

				integer_value = comp_integer_add(comp_integer_mul(integer_value, comp_integer_from_u64(16)), comp_integer_from_s64(hex));

				curr += 1;
			}
		}
		else if (base >= '0' && base <= '9')
		{
			while (*curr >= '0' && *curr <= '9')
			{
				integer_value = comp_integer_add(comp_integer_mul(integer_value, comp_integer_from_u64(10)), comp_integer_from_u64(*curr - '0'));

				curr += 1;
			}
		}
		else
		{
			parse_error_fatal(core, source_id_at(core, curr + 1), CompileError::LexNumberUnexpectedCharacterAfterInteger);
		}

		if (curr == token.begin + 1)
			parse_error_fatal(core, token_source(core, token), CompileError::LexNumberWithBaseMissingDigits);

		if (curr != token.begin + token.size)
			parse_error_fatal(core, source_id_at(core, curr), CompileError::LexNumberUnexpectedCharacterAfterInteger);
	}
	else
	{
		ASSERT_OR_IGNORE(token.size == 1);

		// We wouldn't be here if the token didn't start with a digit.
		ASSERT_OR_IGNORE(*curr >= '0' && *curr <= '9');

		integer_value = comp_integer_from_u64(*curr - '0');

		curr += 1;
	}

	return integer_value;
}

static CompFloatValue token_lit_float_value(CoreData* core, SourcedToken token) noexcept
{
	const char8* curr = token.begin;

	while (*curr >= '0' && *curr <= '9')
		curr += 1;

	if (*curr != '.')
		parse_error_fatal(core, source_id_at(core, curr), CompileError::LexNumberUnexpectedCharacterAfterInteger);


	curr += 1;

	if (*curr < '0' || *curr > '9')
		parse_error_fatal(core, source_id_at(core, curr), CompileError::LexNumberUnexpectedCharacterAfterDecimalPoint);

	while (*curr >= '0' && *curr <= '9')
		curr += 1;

	if (*curr == 'e')
	{
		curr += 1;

		if (*curr == '+' || *curr == '-')
			curr += 1;

		while (*curr >= '0' && *curr <= '9')
			curr += 1;
	}

	if (is_identifier_continuation_char(*curr))
		parse_error_fatal(core, source_id_at(core, curr), CompileError::LexNumberUnexpectedCharacterAfterFloat);

	char8* strtod_end;

	errno = 0;

	const f64 float_value = strtod(token.begin, &strtod_end);

	ASSERT_OR_IGNORE(strtod_end == curr);

	if (errno == ERANGE)
		parse_error_fatal(core, token_source(core, token), CompileError::LexNumberFloatTooLarge);

	return comp_float_from_f64(float_value);
}



static SourcedToken next(CoreData* core) noexcept
{
	u32* const curr_token = core->parser.curr_token;

	const SmallToken small = *reinterpret_cast<SmallToken*>(curr_token);

	const Token kind = small.kind;

	u16 size = small.size;

	u32 offset_from_prev = small.offset_from_prev;

	if (size == 0)
	{
		size = static_cast<u16>(offset_from_prev);

		offset_from_prev = curr_token[1];

		core->parser.curr_token = curr_token + 2;
	}
	else
	{
		core->parser.curr_token = curr_token + 1;
	}

	const char8* begin = core->parser.prev_token_end + offset_from_prev;

	core->parser.prev_token_end = begin + size;

	return SourcedToken{ kind, size, begin };
}

static SourcedToken peek(CoreData* core) noexcept
{
	const u32* const curr_token = core->parser.curr_token;

	const SmallToken small = *reinterpret_cast<const SmallToken*>(curr_token);

	const Token kind = small.kind;

	u16 size = small.size;

	u32 offset_from_prev = small.offset_from_prev;

	if (size == 0)
	{
		size = static_cast<u16>(offset_from_prev);

		offset_from_prev = curr_token[1];
	}

	const char8* begin = core->parser.prev_token_end + offset_from_prev;

	return SourcedToken{ kind, size, begin };
}

static SourcedToken peek_n(CoreData* core, u32 n) noexcept
{
	ASSERT_OR_IGNORE(n != 0);

	const u32* curr_token = core->parser.curr_token;

	const char8* prev_token_end = core->parser.prev_token_end;

	for (u32 i = 0; i != n; ++i)
	{
		const SmallToken small = *reinterpret_cast<const SmallToken*>(curr_token);

		if (small.kind == Token::END_OF_SOURCE)
			break;

		u16 size = small.size;

		u32 offset_from_prev = small.offset_from_prev;

		if (size == 0)
		{
			size = static_cast<u16>(offset_from_prev);

			offset_from_prev = curr_token[1];
			
			curr_token += 2;
		}
		else
		{
			curr_token += 1;
		}

		prev_token_end += offset_from_prev + size;
	}

	const SmallToken small = *reinterpret_cast<const SmallToken*>(curr_token);

	const Token kind = small.kind;

	u16 size = small.size;

	u32 offset_from_prev = small.offset_from_prev;

	if (small.size == 0)
	{
		size = static_cast<u16>(offset_from_prev);

		offset_from_prev = curr_token[1];
	}

	return SourcedToken{ kind, size, prev_token_end + offset_from_prev };
}

static void skip(CoreData* core) noexcept
{
	u32* const curr_token = core->parser.curr_token;

	const SmallToken small = *reinterpret_cast<SmallToken*>(curr_token);

	u16 size = small.size;

	u32 offset_from_prev = small.offset_from_prev;

	if (size == 0)
	{
		size = static_cast<u16>(offset_from_prev);

		offset_from_prev = curr_token[1];

		core->parser.curr_token = curr_token + 2;
	}
	else
	{
		core->parser.curr_token = curr_token + 1;
	}

	core->parser.prev_token_end += offset_from_prev + size;
}



template<typename ...Chars>
static constexpr u64 make_kwd_match(Chars ...chars) noexcept
{
	char8 cs[] = { chars... };
	
	static_assert(sizeof...(chars) <= sizeof(u64));

	const u32 extra_shift = (sizeof(u64) - sizeof...(chars)) * 8;

	u64 result = 0;

	for (u32 i = 0; i != sizeof...(chars); ++i)
		result |= static_cast<u64>(cs[i]) << (extra_shift + i * 8);

	return result;
}

template<char8 ...chars>
static bool is_generic_kwd(SourcedToken token) noexcept
{
	if (sizeof...(chars) != token.size)
		return false;

	if constexpr (sizeof...(chars) <= sizeof(u64))
	{
		constexpr u64 match = make_kwd_match(chars...);

		const u64 content = *reinterpret_cast<const u64*>(token.begin);
		
		const u8 shift = (sizeof(u64) - sizeof...(chars)) * 8;

		const u64 content_shifted = content << shift;

		return content_shifted == match;
	}
	else
	{
		static constexpr const char8 match[] = { chars... };

		return memcmp(token.begin, match, sizeof...(chars)) == 0;
	}
}

static bool is_kwd_eval(SourcedToken token) noexcept
{
	return is_generic_kwd<'e', 'v', 'a', 'l'>(token);
}

static bool is_kwd_let(SourcedToken token) noexcept
{
	return is_generic_kwd<'l', 'e', 't'>(token);
}

static bool is_kwd_pub(SourcedToken token) noexcept
{
	return is_generic_kwd<'p', 'u', 'b'>(token);
}

static bool is_kwd_mut(SourcedToken token) noexcept
{
	return is_generic_kwd<'m', 'u', 't'>(token);
}

static bool is_kwd_global(SourcedToken token) noexcept
{
	return is_generic_kwd<'g', 'l', 'o', 'b', 'a', 'l'>(token);
}

static bool is_kwd_return(SourcedToken token) noexcept
{
	return is_generic_kwd<'r', 'e', 't', 'u', 'r', 'n'>(token);
}

static bool is_kwd_break(SourcedToken token) noexcept
{
	return is_generic_kwd<'b', 'r', 'e', 'a', 'k'>(token);
}

static bool is_kwd_where(SourcedToken token) noexcept
{
	return is_generic_kwd<'w', 'h', 'e', 'r', 'e'>(token);
}

static bool is_kwd_if(SourcedToken token) noexcept
{
	return is_generic_kwd<'i', 'f'>(token);
}

static bool is_kwd_then(SourcedToken token) noexcept
{
	return is_generic_kwd<'t', 'h', 'e', 'n'>(token);
}

static bool is_kwd_else(SourcedToken token) noexcept
{
	return is_generic_kwd<'e', 'l', 's', 'e'>(token);
}

static bool is_kwd_for(SourcedToken token) noexcept
{
	return is_generic_kwd<'f', 'o', 'r'>(token);
}

static bool is_kwd_do(SourcedToken token) noexcept
{
	return is_generic_kwd<'d', 'o'>(token);
}

static bool is_kwd_finally(SourcedToken token) noexcept
{
	return is_generic_kwd<'f', 'i', 'n', 'a', 'l', 'l', 'y'>(token);
}

static bool is_kwd_switch(SourcedToken token) noexcept
{
	return is_generic_kwd<'s', 'w', 'i', 't', 'c', 'h'>(token);
}

static bool is_kwd_case(SourcedToken token) noexcept
{
	return is_generic_kwd<'c', 'a', 's', 'e'>(token);
}

static bool is_kwd_requires(SourcedToken token) noexcept
{
	return is_generic_kwd<'r', 'e', 'q', 'u', 'i', 'r', 'e', 's'>(token);
}

static bool is_kwd_ensures(SourcedToken token) noexcept
{
	return is_generic_kwd<'e', 'n', 's', 'u', 'r', 'e', 's'>(token);
}

static bool is_kwd_proc(SourcedToken token) noexcept
{
	return is_generic_kwd<'p', 'r', 'o', 'c'>(token);
}

static bool is_kwd_func(SourcedToken token) noexcept
{
	return is_generic_kwd<'f', 'u', 'n', 'c'>(token);
}

static bool is_kwd_trait(SourcedToken token) noexcept
{
	return is_generic_kwd<'t', 'r', 'a', 'i', 't'>(token);
}

static bool is_kwd_catch(SourcedToken token) noexcept
{
	return is_generic_kwd<'c', 'a', 't', 'c', 'h'>(token);
}

static bool is_kwd_impl(SourcedToken token) noexcept
{
	return is_generic_kwd<'i', 'm', 'p', 'l'>(token);
}

static bool is_kwd_definition_start(SourcedToken token) noexcept
{
	return is_kwd_let(token) || is_kwd_pub(token) || is_kwd_mut(token) || is_kwd_global(token);
}



static void pop_operator(CoreData* core, OperatorStack* stack) noexcept
{
	ASSERT_OR_IGNORE(stack->operator_top != 0);

	const OperatorDescWithSource top = stack->operators[stack->operator_top - 1];

	stack->operator_top -= 1;

	if (top.operator_desc.node_type == AstTag::INVALID)
		return;

	if (stack->operand_count <= top.operator_desc.is_binary)
	{
		const CompileError error =  top.operator_desc.is_binary
			? CompileError::ParseBinaryOperatorMissingOperand
			: CompileError::ParseUnaryOperatorMissingOperand;

		parse_error_fatal(core, stack->expression_source_id, error);
	}

	if (top.operator_desc.is_binary)
		stack->operand_count -= 1;

	const AstBuilderToken operator_token = push_node(core, stack->operand_tokens[stack->operand_count - 1], top.source_id, top.operator_desc.node_flags, top.operator_desc.node_type);

	stack->operand_tokens[stack->operand_count - 1] = operator_token;
}

static bool pop_to_precedence(CoreData* core, OperatorStack* stack, u8 precedence, bool pop_equal) noexcept
{
	while (stack->operator_top != 0)
	{
		const OperatorDescWithSource top = stack->operators[stack->operator_top - 1];

		if (top.operator_desc.precedence > precedence || (top.operator_desc.precedence == precedence && !pop_equal))
			return true;

		pop_operator(core, stack);
	}

	return false;
}

static void push_operand(CoreData* core, OperatorStack* stack, AstBuilderToken operand_token) noexcept
{
	if (stack->operand_count == array_count(stack->operand_tokens) - 1)
		parse_error_fatal(core, stack->expression_source_id, CompileError::ParseOpenOperandCountTooLarge);

	stack->operand_tokens[stack->operand_count] = operand_token;

	stack->operand_count += 1;
}

static void push_operator(CoreData* core, OperatorStack* stack, OperatorDescWithSource op) noexcept
{
	if (op.operator_desc.node_type != AstTag::INVALID)
		pop_to_precedence(core, stack, op.operator_desc.precedence, op.operator_desc.is_right_to_left);

	if (stack->operator_top == array_count(stack->operators))
		parse_error_fatal(core, stack->expression_source_id, CompileError::ParseOpenOperatorCountTooLarge);

	stack->operators[stack->operator_top] = op;

	stack->operator_top += 1;
}

static void remove_lparen(OperatorStack* stack) noexcept
{
	ASSERT_OR_IGNORE(stack->operator_top != 0 && stack->operators[stack->operator_top - 1].operator_desc.node_type == AstTag::INVALID);

	stack->operator_top -= 1;
}

static AstBuilderToken pop_remaining(CoreData* core, OperatorStack* stack) noexcept
{
	while (stack->operator_top != 0)
		pop_operator(core, stack);

	if (stack->operand_count != 1)
		parse_error_fatal(core, stack->expression_source_id, CompileError::ParseOperatorOperandCountMismatch);

	return stack->operand_tokens[0];
}



static AstBuilderToken parse_expr(CoreData* core, bool allow_complex) noexcept;

static AstBuilderToken parse_definition(CoreData* core, bool is_optional_type, bool is_optional_value, bool is_param, Maybe<SourceId>* out_variadic_source_id) noexcept
{
	AstFlag flags = AstFlag::EMPTY;

	SourcedToken token = next(core);

	const SourceId source_id = token_source(core, token);

	if (is_param && is_kwd_eval(token))
	{
		flags |= AstFlag::Definition_IsEval;

		token = next(core);
	}

	if (is_kwd_let(token))
	{
		token = next(core);
	}
	else
	{
		while (true)
		{
			if (is_kwd_pub(token))
			{
				if (is_param)
					parse_error_continuable(core, token_source(core, token), CompileError::ParseFunctionParameterIsPub);

				if ((flags & AstFlag::Definition_IsPub) != AstFlag::EMPTY)
					parse_error_continuable(core, token_source(core, token), CompileError::ParseDefinitionMultiplePub);

				flags |= AstFlag::Definition_IsPub;
			}
			else if (is_kwd_mut(token))
			{
				if ((flags & AstFlag::Definition_IsMut) != AstFlag::EMPTY)
					parse_error_continuable(core, token_source(core, token), CompileError::ParseDefinitionMultipleMut);

				flags |= AstFlag::Definition_IsMut;
			}
			else if (is_kwd_global(token))
			{
				if ((flags & AstFlag::Definition_IsGlobal) != AstFlag::EMPTY)
					parse_error_continuable(core, token_source(core, token), CompileError::ParseDefinitionMultipleMut);

				flags |= AstFlag::Definition_IsGlobal;
			}
			else
			{
				break;
			}

			token = next(core);
		}
	}

	const IdentifierId identifier_id = token_identifier(core, token, CompileError::ParseDefinitionMissingName);

	token = peek(core);

	AstBuilderToken first_child_token = AstBuilderToken::NO_CHILDREN;

	if (token.tag == Token::Colon)
	{
		flags |= AstFlag::Definition_HasType;

		skip(core);

		token = peek(core);

		if (is_param && token.tag == Token::TypVar)
		{
			const SourceId variadic_source_id = token_source(core, token);

			*out_variadic_source_id = some(variadic_source_id);

			skip(core);

			const AstBuilderToken expr_token = parse_expr(core, false);

			first_child_token = push_node(core, expr_token, variadic_source_id, AstFlag::EMPTY, AstTag::UOpTypeVarArgs);
		}
		else
		{
			if (is_param)
				*out_variadic_source_id = none<SourceId>();

			first_child_token = parse_expr(core, false);
		}

		token = peek(core);
	}
	else if (!is_optional_type)
	{
		parse_error_continuable(core, token_source(core, token), CompileError::ParseDefinitionMissingColon);
	}

	if (token.tag == Token::OpSet)
	{
		skip(core);

		const AstBuilderToken value_token = parse_expr(core, true);

		if (first_child_token == AstBuilderToken::NO_CHILDREN)
			first_child_token = value_token;
	}
	else if (!is_optional_value)
	{
		parse_error_continuable(core, token_source(core, token), CompileError::ParseDefinitionMissingEquals);
	}

	return push_node(core, first_child_token, source_id, flags, AstDefinitionData{ identifier_id, ReferenceListId::INVALID });
}

static AstBuilderToken parse_return(CoreData* core) noexcept
{
	const SourcedToken kwd_return = next(core);

	ASSERT_OR_IGNORE(is_kwd_return(kwd_return));

	const AstBuilderToken value_token = parse_expr(core, true);

	return push_node(core, value_token, token_source(core, kwd_return), AstFlag::EMPTY, AstTag::Return);
}

static AstBuilderToken parse_break(CoreData* core) noexcept
{
	const SourcedToken kwd_break = next(core);

	ASSERT_OR_IGNORE(is_kwd_break(kwd_break));

	const AstBuilderToken value_token = parse_expr(core, true);

	return push_node(core, value_token, token_source(core, kwd_break), AstFlag::EMPTY, AstTag::Break);
}

static AstBuilderToken parse_argument(CoreData* core) noexcept
{
	const SourcedToken token = peek(core);

	if (is_kwd_definition_start(token) || peek_n(core, 1).tag == Token::Colon)
		return parse_definition(core, true, true, false, nullptr);
	else
		return parse_expr(core, true);
}

static AstBuilderToken parse_statement(CoreData* core, bool* out_is_definition) noexcept
{
	const SourcedToken token = peek(core);

	const bool is_definition = is_kwd_definition_start(token);

	*out_is_definition = is_definition;

	if (is_definition)
		return parse_definition(core, true, false, false, nullptr);
	else if (is_kwd_return(token))
		return parse_return(core);
	else if (is_kwd_break(token))
		return parse_break(core);
	else
		return parse_expr(core, true);
}

static AstBuilderToken parse_where(CoreData* core) noexcept
{
	const SourcedToken kwd_where = next(core);

	ASSERT_OR_IGNORE(is_kwd_where(kwd_where));

	const SourceId source_id = token_source(core, kwd_where);

	const AstBuilderToken first_child_token = parse_definition(core, true, false, false, nullptr);

	u16 definition_count = 0;

	while (true)
	{
		if (peek(core).tag != Token::Comma)
			break;

		skip(core);

		const SourcedToken definition_start = peek(core);

		parse_definition(core, true, false, false, nullptr);

		if (definition_count == UINT16_MAX)
			parse_error_continuable(core, token_source(core, definition_start), CompileError::ScopeTooManyDefinitions);

		definition_count += 1;
	}

	return push_node(core, first_child_token, source_id, AstFlag::EMPTY, AstWhereData{ definition_count });
}

static AstBuilderToken parse_if(CoreData* core) noexcept
{
	const SourcedToken kwd_if = next(core);

	ASSERT_OR_IGNORE(is_kwd_if(kwd_if));

	AstFlag flags = AstFlag::EMPTY;

	const SourceId source_id = token_source(core, kwd_if);

	const AstBuilderToken first_child_token = parse_expr(core, false);

	SourcedToken token = peek(core);

	if (is_kwd_where(token))
	{
		flags |= AstFlag::If_HasWhere;

		parse_where(core);

		token = peek(core);
	}

	if (is_kwd_then(token))
		skip(core);

	bool consequent_is_definition;

	parse_statement(core, &consequent_is_definition);

	if (consequent_is_definition)
		parse_error_continuable(core, token_source(core, token), CompileError::ParseUnexpectedTopLevelExpr);

	token = peek(core);

	if (is_kwd_else(token))
	{
		flags |= AstFlag::If_HasElse;

		skip(core);

		bool alternative_is_definition;

		parse_statement(core, &alternative_is_definition);

		if (alternative_is_definition)
			parse_error_continuable(core, token_source(core, token), CompileError::ParseUnexpectedTopLevelExpr);
	}

	return push_node(core, first_child_token, source_id, flags, AstTag::If);
}

static AstBuilderToken try_parse_foreach(CoreData* core, SourceId source_id) noexcept
{
	bool is_foreach = false;

	SourcedToken token = peek(core);

	if (is_kwd_definition_start(token))
	{
		is_foreach = true;
	}
	else
	{
		const SourcedToken lookahead_1 = peek_n(core, 1);

		is_foreach = lookahead_1.tag == Token::ThinArrowL || lookahead_1.tag == Token::Comma;
	}

	if (!is_foreach)
		return AstBuilderToken::NO_CHILDREN;

	AstFlag flags = AstFlag::EMPTY;

	const AstBuilderToken first_child_token = parse_definition(core, true, true, false, nullptr);

	token = peek(core);

	if (token.tag == Token::Comma)
	{
		flags |= AstFlag::ForEach_HasIndex;

		skip(core);

		parse_definition(core, true, true, false, nullptr);

		token = peek(core);
	}

	if (token.tag != Token::ThinArrowL)
		parse_error_fatal(core, token_source(core, token), CompileError::ParseForeachExpectThinArrowLeft);

	skip(core);

	parse_expr(core, false);

	token = peek(core);

	if (is_kwd_where(token))
	{
		flags |= AstFlag::ForEach_HasWhere;

		parse_where(core);

		token = peek(core);
	}

	if (is_kwd_do(token))
		skip(core);

	parse_expr(core, true);

	token = peek(core);

	if (is_kwd_finally(token))
	{
		flags |= AstFlag::ForEach_HasFinally;

		parse_expr(core, true);
	}

	return push_node(core, first_child_token, source_id, flags, AstTag::ForEach);
}

static AstBuilderToken parse_for(CoreData* core) noexcept
{
	const SourcedToken kwd_for = next(core);

	ASSERT_OR_IGNORE(is_kwd_for(kwd_for));

	AstFlag flags = AstFlag::EMPTY;

	const SourceId source_id = token_source(core, kwd_for);

	const AstBuilderToken foreach_token = try_parse_foreach(core, source_id);

	if (foreach_token != AstBuilderToken::NO_CHILDREN)
		return foreach_token;

	const AstBuilderToken first_child_token = parse_expr(core, false);

	SourcedToken token = peek(core);

	if (token.tag == Token::Comma)
	{
		flags |= AstFlag::For_HasStep;

		skip(core);

		parse_expr(core, true);

		token = peek(core);
	}

	if (is_kwd_where(token))
	{
		flags |= AstFlag::For_HasWhere;

		parse_where(core);

		token = peek(core);
	}

	if (is_kwd_do(token))
		skip(core);

	parse_expr(core, true);

	token = peek(core);

	if (is_kwd_finally(token))
	{
		flags |= AstFlag::For_HasFinally;

		parse_expr(core, true);
	}

	return push_node(core, first_child_token, source_id, flags, AstTag::For);
}

static AstBuilderToken parse_case(CoreData* core) noexcept
{
	const SourcedToken kwd_case = next(core);

	ASSERT_OR_IGNORE(is_kwd_case(kwd_case));

	const SourceId source_id = token_source(core, kwd_case);

	const AstBuilderToken first_child_token = parse_expr(core, false);

	SourcedToken token = next(core);

	if (token.tag != Token::ThinArrowR)
		parse_error_fatal(core, token_source(core, token), CompileError::ParseCaseMissingThinArrowRight);

	(void) parse_expr(core, true);

	return push_node(core, first_child_token, source_id, AstFlag::EMPTY, AstTag::Case);
}

static AstBuilderToken parse_switch(CoreData* core) noexcept
{
	const SourcedToken kwd_switch = next(core);

	ASSERT_OR_IGNORE(is_kwd_switch(kwd_switch));

	AstFlag flags = AstFlag::EMPTY;

	const SourceId source_id = token_source(core, kwd_switch);

	const AstBuilderToken first_child_token = parse_expr(core, false);

	SourcedToken token = peek(core);

	if (is_kwd_where(token))
	{
		flags |= AstFlag::Switch_HasWhere;

		parse_where(core);

		token = peek(core);
	}

	if (is_kwd_case(token))
	{
		while (true)
		{
			parse_case(core);

			token = peek(core);

			if (!is_kwd_case(token))
				break;
		}
	}
	else
	{
		parse_error_continuable(core, token_source(core, token), CompileError::ParseSwitchMissingCase);
	}

	return push_node(core, first_child_token, source_id, flags, AstTag::Switch);
}

static AstBuilderToken parse_requires(CoreData* core) noexcept
{
	const SourcedToken kwd_requires = next(core);

	ASSERT_OR_IGNORE(is_kwd_requires(kwd_requires));

	const SourceId source_id = token_source(core, kwd_requires);

	const AstBuilderToken first_child_token = parse_expr(core, false);

	while (true)
	{
		if (peek(core).tag != Token::Comma)
			break;

		skip(core);

		parse_expr(core, false);
	}

	return push_node(core, first_child_token, source_id, AstFlag::EMPTY, AstTag::Requires);
}

static AstBuilderToken parse_ensures(CoreData* core) noexcept
{
	const SourcedToken kwd_ensures = next(core);

	ASSERT_OR_IGNORE(is_kwd_ensures(kwd_ensures));

	const SourceId source_id = token_source(core, kwd_ensures);

	const AstBuilderToken first_child_token = parse_expr(core, false);

	while (true)
	{
		if (peek(core).tag != Token::Comma)
			break;

		skip(core);

		parse_expr(core, false);
	}

	return push_node(core, first_child_token, source_id, AstFlag::EMPTY, AstTag::Ensures);
}

static AstBuilderToken parse_signature(CoreData* core) noexcept
{
	AstFlag flags = AstFlag::EMPTY;

	SourcedToken token = next(core);

	const SourceId func_source_id = token_source(core, token);

	if (is_kwd_proc(token))
		flags |= AstFlag::Signature_IsProc;
	else
		ASSERT_OR_IGNORE(is_kwd_func(token));

	token = next(core);

	const SourceId parameter_list_source_id = token_source(core, token);

	if (token.tag != Token::ParenL)
	{
		const CompileError error = (flags & AstFlag::Signature_IsProc) == AstFlag::EMPTY ? CompileError::ParseSignatureMissingParenthesisAfterProc : CompileError::ParseSignatureMissingParenthesisAfterFunc;

		parse_error_fatal(core, parameter_list_source_id, error);
	}

	token = peek(core);

	AstBuilderToken first_parameter_token = AstBuilderToken::NO_CHILDREN;

	u32 param_count = 0;

	Maybe<SourceId> variadic_source_id = none<SourceId>();

	while (token.tag != Token::ParenR)
	{
		// Only report this for the first parameter after the maximum by
		// performing a strict equality check.
		if (param_count == MAX_FUNC_PARAM_COUNT)
			parse_error_continuable(core, token_source(core, token), CompileError::ParseSignatureTooManyParameters);

		if (is_some(variadic_source_id))
			parse_error_continuable(core, get(variadic_source_id), CompileError::ParseDefinitionUnexpectedVariadic);

		// Reset `has_variadic` to avoid duplicate error messages.
		variadic_source_id = none<SourceId>();

		param_count += 1;

		const AstBuilderToken parameter_token = parse_definition(core, true, true, true, &variadic_source_id);

		if (first_parameter_token == AstBuilderToken::NO_CHILDREN)
			first_parameter_token = parameter_token;

		token = peek(core);

		if (token.tag == Token::Comma)
			skip(core);
		else if (token.tag != Token::ParenR)
			parse_error_fatal(core, token_source(core, token), CompileError::ParseSignatureUnexpectedParameterListEnd);
	}

	const AstBuilderToken parameter_list_token = push_node(core, first_parameter_token, parameter_list_source_id, AstFlag::EMPTY, AstTag::ParameterList);

	skip(core);

	token = peek(core);

	if (token.tag != Token::ThinArrowR)
		parse_error_fatal(core, token_source(core, token), CompileError::ParseSignatureMissingReturnType);

	skip(core);

	// Return type
	parse_expr(core, false);

	token = peek(core);

	if (is_kwd_requires(token))
	{
		flags |= AstFlag::Signature_HasRequires;

		// Requires
		parse_requires(core);

		token = peek(core);
	}

	if (is_kwd_ensures(token))
	{
		flags |= AstFlag::Signature_HasEnsures;

		// Ensures
		parse_ensures(core);
	}

	return push_node(core, parameter_list_token, func_source_id, flags, AstSignatureData{ none<ClosureListId>(), static_cast<u8>(param_count) });
}

static AstBuilderToken parse_func(CoreData* core) noexcept
{
	AstFlag flags = AstFlag::EMPTY;

	SourcedToken token = peek(core);

	const SourceId func_source_id = token_source(core, token);

	const AstBuilderToken signature_token = parse_signature(core);

	token = peek(core);

	if (token.tag != Token::WideArrowR)
		return signature_token;

	skip(core);

	parse_expr(core, true);

	return push_node(core, signature_token, func_source_id, flags, AstFuncData{ none<ClosureListId>() });
}

static AstBuilderToken parse_trait(CoreData* core) noexcept
{
	const SourcedToken kwd_trait = next(core);

	ASSERT_OR_IGNORE(is_kwd_trait(kwd_trait));

	AstFlag flags = AstFlag::EMPTY;

	const SourceId source_id = token_source(core, kwd_trait);

	SourcedToken token = next(core);

	const SourceId parameter_list_source_id = token_source(core, token);

	if (token.tag != Token::ParenL)
		parse_error_fatal(core, parameter_list_source_id, CompileError::ParseSignatureMissingParenthesisAfterTrait);

	token = next(core);

	AstBuilderToken first_parameter_token = AstBuilderToken::NO_CHILDREN;

	u32 parameter_count = 0;

	while (token.tag != Token::ParenR)
	{
		parameter_count += 1;

		const IdentifierId identifier_id = token_identifier(core, token, CompileError::ParseTraitParameterMissingName);

		const AstBuilderToken parameter_token = push_node(core, AstBuilderToken::NO_CHILDREN, token_source(core, token), AstFlag::EMPTY, AstDefinitionData{ identifier_id, ReferenceListId::INVALID });

		if (first_parameter_token == AstBuilderToken::NO_CHILDREN)
			first_parameter_token = parameter_token;

		token = next(core);

		if (token.tag == Token::Comma)
			token = next(core);
		else if (token.tag != Token::ParenR)
			parse_error_fatal(core, token_source(core, token), CompileError::ParseSignatureMissingParenthesisAfterTrait);
	}

	const AstBuilderToken first_child_token = push_node(core, first_parameter_token, parameter_list_source_id, AstFlag::EMPTY, AstTraitParameterListData{ parameter_count });

	token = next(core);

	if (is_kwd_requires(token))
	{
		parse_requires(core);

		token = next(core);
	}

	if (token.tag != Token::CurlyL)
		parse_error_fatal(core, token_source(core, token), CompileError::ParseTraitExpectOpeningCurly);

	while (true)
	{
		token = peek(core);

		if (token.tag == Token::CurlyR)
			break;

		parse_definition(core, false, true, false, nullptr);
	}

	skip(core);

	return push_node(core, first_child_token, source_id, flags, AstTag::Trait);
}

static AstBuilderToken parse_expr(CoreData* core, bool allow_complex) noexcept
{
	SourcedToken token = peek(core);

	OperatorStack stack;
	stack.operator_top = 0;
	stack.operand_count = 0;
	stack.expression_source_id = token_source(core, token);

	bool expecting_operand = true;

	while (true)
	{
		const SourceId source_id = token_source(core, token);

		if (expecting_operand)
		{
			if (token.tag == Token::Ident)
			{
				u8 token_ordinal;

				const IdentifierId identifier_id = id_and_attachment_from_identifier(core, Range{ token.begin, token.size }, &token_ordinal);

				if (token_ordinal == 0)
				{
					expecting_operand = false;

					const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstIdentifierData{ { identifier_id }, NameBinding{} });

					push_operand(core, &stack, value_token);

					skip(core);

					token = peek(core);

					continue;
				}

				token.tag = static_cast<Token>(token_ordinal);
			}

			if (token.tag == Token::LitString)
			{
				expecting_operand = false;

				const LitStringInfo string_value = token_lit_string_value(core, token);

				const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstLitStringData{ string_value.begin, string_value.size });

				push_operand(core, &stack, value_token);
			}
			else if (token.tag == Token::LitFloat)
			{
				expecting_operand = false;

				const CompFloatValue float_value = token_lit_float_value(core, token);

				const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstLitFloatData{ float_value });

				push_operand(core, &stack, value_token);
			}
			else if (token.tag == Token::LitInteger)
			{
				expecting_operand = false;

				const CompIntegerValue integer_value = token_lit_integer_value(core, token);

				const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstLitIntegerData{ integer_value });

				push_operand(core, &stack, value_token);
			}
			else if (token.tag == Token::LitChar)
			{
				expecting_operand = false;

				const u32 char_value = token_lit_char_value(core, token);

				const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstLitCharData{ char_value });

				push_operand(core, &stack, value_token);
			}
			else if (token.tag == Token::Wildcard)
			{
				expecting_operand = false;

				const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstTag::Wildcard);

				push_operand(core, &stack, value_token);
			}
			else if (token.tag == Token::CompositeInitializer)
			{
				expecting_operand = false;

				skip(core);

				token = peek(core);

				AstBuilderToken first_child_token = AstBuilderToken::NO_CHILDREN;

				while (token.tag != Token::CurlyR)
				{
					const AstBuilderToken curr_token = parse_expr(core, true);

					if (first_child_token == AstBuilderToken::NO_CHILDREN)
						first_child_token = curr_token;

					token = peek(core);

					if (token.tag == Token::Comma)
					{
						skip(core);

						token = peek(core);
					}
					else if (token.tag != Token::CurlyR)
					{
						parse_error_fatal(core, token_source(core, token), CompileError::ParseCompositeLiteralUnexpectedToken);
					}
				}

				const AstBuilderToken composite_token = push_node(core, first_child_token, source_id, AstFlag::EMPTY, AstTag::CompositeInitializer);

				push_operand(core, &stack, composite_token);
			}
			else if (token.tag == Token::ArrayInitializer)
			{
				expecting_operand = false;

				skip(core);

				token = peek(core);

				AstBuilderToken first_child_token = AstBuilderToken::NO_CHILDREN;

				while (token.tag != Token::BracketR)
				{
					const AstBuilderToken curr_token = parse_expr(core, true);

					if (first_child_token == AstBuilderToken::NO_CHILDREN)
						first_child_token = curr_token;

					token = peek(core);

					if (token.tag == Token::Comma)
					{
						skip(core);

						token = peek(core);
					}
					else if (token.tag != Token::BracketR)
					{
						parse_error_fatal(core, token_source(core, token), CompileError::ParseArrayLiteralUnexpectedToken);
					}
				}

				const AstBuilderToken array_token = push_node(core, first_child_token, source_id, AstFlag::EMPTY, AstTag::ArrayInitializer);

				push_operand(core, &stack, array_token);
			}
			else if (token.tag == Token::BracketL) // Array Type
			{
				skip(core);

				const AstBuilderToken count_token = parse_expr(core, false);

				token = peek(core);

				if (token.tag != Token::BracketR)
					parse_error_fatal(core, token_source(core, token), CompileError::ParseArrayTypeUnexpectedToken);

				push_operand(core, &stack, count_token);

				push_operator(core, &stack, OperatorDescWithSource{ { AstTag::OpTypeArray, AstFlag::EMPTY, 2, false, true }, source_id });
			}
			else if (token.tag == Token::CurlyL) // Block
			{
				expecting_operand = false;

				skip(core);

				token = peek(core);

				AstBuilderToken first_child_token = AstBuilderToken::NO_CHILDREN;

				u16 definition_count = 0;

				while (token.tag != Token::CurlyR)
				{
					bool is_definition;

					const AstBuilderToken curr_token = parse_statement(core, &is_definition);

					if (first_child_token == AstBuilderToken::NO_CHILDREN)
						first_child_token = curr_token;

					if (definition_count == UINT16_MAX)
						parse_error_continuable(core, token_source(core, token), CompileError::ScopeTooManyDefinitions);

					definition_count += 1;
	
					token = peek(core);
				}

				const AstBuilderToken block_token = push_node(core, first_child_token, source_id, AstFlag::EMPTY, AstBlockData{ definition_count });

				push_operand(core, &stack, block_token);
			}
			else if (token.tag == Token::KwdIf)
			{
				expecting_operand = false;

				const AstBuilderToken if_token = parse_if(core);

				push_operand(core, &stack, if_token);

				token = peek(core);

				continue;
			}
			else if (token.tag == Token::KwdFor)
			{
				expecting_operand = false;

				const AstBuilderToken for_token = parse_for(core);

				push_operand(core, &stack, for_token);

				token = peek(core);

				continue;
			}
			else if (token.tag == Token::KwdSwitch)
			{
				expecting_operand = false;

				const AstBuilderToken switch_token = parse_switch(core);

				push_operand(core, &stack, switch_token);

				token = peek(core);

				continue;
			}
			else if (token.tag == Token::KwdFunc || token.tag == Token::KwdProc)
			{
				expecting_operand = false;

				const AstBuilderToken func_token = parse_func(core);

				push_operand(core, &stack, func_token);

				token = peek(core);

				continue;
			}
			else if (token.tag == Token::KwdTrait)
			{
				expecting_operand = false;

				const AstBuilderToken trait_token = parse_trait(core);

				push_operand(core, &stack, trait_token);

				token = peek(core);

				continue;
			}
			else if (token.tag == Token::KwdUnreachable)
			{
				expecting_operand = false;

				const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstTag::Unreachable);

				push_operand(core, &stack, value_token);
			}
			else if (token.tag == Token::KwdUndefined)
			{
				expecting_operand = false;

				const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstTag::Undefined);

				push_operand(core, &stack, value_token);
			}
			else if (token.tag == Token::KwdSelf)
			{
				expecting_operand = false;

				const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstTag::Self);

				push_operand(core, &stack, value_token);
			}
			else if (token.tag == Token::Builtin)
			{
				expecting_operand = false;

				u8 attachment;

				(void) id_and_attachment_from_identifier(core, Range{ token.begin, token.size }, &attachment);

				if (attachment == 0)
					parse_error_continuable(core, source_id, CompileError::LexBuiltinUnknown);

				const AstBuilderToken value_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstBuiltinData{ static_cast<Builtin>(attachment) });

				push_operand(core, &stack, value_token);
			}
			else if (token.tag == Token::OpMemberOrRef)
			{
				expecting_operand = false;

				skip(core);

				token = peek(core);

				const IdentifierId identifier_id = token_identifier(core, token, CompileError::ParseImpliedMemberUnexpectedToken);

				const AstBuilderToken implied_member_token = push_node(core, AstBuilderToken::NO_CHILDREN, source_id, AstFlag::EMPTY, AstImpliedMemberData{ identifier_id });

				push_operand(core, &stack, implied_member_token);
			}
			else // Unary operator
			{
				if (token.tag == Token::TypVar)
					parse_error_continuable(core, source_id, CompileError::ParseDefinitionUnexpectedVariadic);

				const u8 token_ordinal = static_cast<u8>(token.tag);;

				const u8 lo_ordinal = static_cast<u8>(Token::ParenL);

				const u8 hi_ordinal = static_cast<u8>(Token::OpAdd);

				if (token_ordinal < lo_ordinal || token_ordinal > hi_ordinal)
					parse_error_fatal(core, token_source(core, token), CompileError::ParseExprExpectOperand);

				OperatorDesc op = UNARY_OPERATOR_DESCS[token_ordinal - lo_ordinal];

				skip(core);

				token = peek(core);

				if (op.node_flags == AstFlag::Type_IsMut)
				{
					if (is_kwd_mut(token))
					{
						skip(core);

						token = peek(core);
					}
					else
					{
						op.node_flags = AstFlag::EMPTY;
					}
				}

				push_operator(core, &stack, { op, source_id });

				continue;
			}
		}
		else
		{
			if (token.tag == Token::Ident)
			{
				if (is_kwd_catch(token))
					token.tag = Token::KwdCatch;
				else if (is_kwd_impl(token))
					token.tag = Token::KwdImpl;
				else
					break;
			}

			if (token.tag == Token::ParenL) // Function call
			{
				ASSERT_OR_IGNORE(stack.operand_count != 0);

				pop_to_precedence(core, &stack, 1, true);

				skip(core);

				token = peek(core);

				u32 arg_count = 0;

				while (token.tag != Token::ParenR)
				{
					// Only report this for the first parameter after the
					// maximum by performing a strict equality check.
					if (arg_count == MAX_FUNC_PARAM_COUNT)
						parse_error_continuable(core, token_source(core, token), CompileError::ParseCallTooManyArguments);

					arg_count += 1;

					parse_argument(core);

					token = peek(core);

					if (token.tag == Token::Comma)
					{
						skip(core);

						token = peek(core);
					}
					else if (token.tag != Token::ParenR)
					{
						parse_error_fatal(core, token_source(core, token), CompileError::ParseCallUnexpectedToken);
					}
				}

				const AstBuilderToken call_token = push_node(core, stack.operand_tokens[stack.operand_count - 1], source_id, AstFlag::EMPTY, AstTag::Call);

				stack.operand_tokens[stack.operand_count - 1] = call_token;
			}
			else if (token.tag== Token::ParenR) // Closing parenthesis
			{
				if (!pop_to_precedence(core, &stack, 10, false))
				{
					ASSERT_OR_IGNORE(stack.operand_count == 1);

					// No need for stack.pop_remaining; pop_to_precedence already
					// popped everything.
					return stack.operand_tokens[stack.operand_count - 1];
				}

				remove_lparen(&stack);
			}
			else if (token.tag == Token::BracketL) // Array Index or Slice
			{
				ASSERT_OR_IGNORE(stack.operand_count != 0);

				pop_to_precedence(core, &stack, 1, true);

				skip(core);

				token = peek(core);

				if (token.tag == Token::DoubleDot)
				{
					AstFlag flags = AstFlag::EMPTY;

					skip(core);

					token = peek(core);

					if (token.tag!= Token::BracketR)
					{
						flags |= AstFlag::OpSliceOf_HasEnd;

						parse_expr(core, false);

						token = peek(core);

						if (token.tag != Token::BracketR)
							parse_error_fatal(core, token_source(core, token), CompileError::ParseSliceUnexpectedToken);
					}

					const AstBuilderToken slice_token = push_node(core, stack.operand_tokens[stack.operand_count - 1], source_id, flags, AstTag::OpSliceOf);

					stack.operand_tokens[stack.operand_count - 1] = slice_token;
				}
				else
				{
					parse_expr(core, false);

					token = peek(core);

					if (token.tag== Token::BracketR)
					{
						const AstBuilderToken index_token = push_node(core, stack.operand_tokens[stack.operand_count - 1], source_id, AstFlag::EMPTY, AstTag::OpArrayIndex);

						stack.operand_tokens[stack.operand_count - 1] = index_token;
					}
					else if (token.tag == Token::DoubleDot)
					{
						AstFlag flags = AstFlag::OpSliceOf_HasBegin;

						skip(core);

						token = peek(core);

						if (token.tag != Token::BracketR)
						{
							flags |= AstFlag::OpSliceOf_HasEnd;

							parse_expr(core, false);

							token = peek(core);

							if (token.tag!= Token::BracketR)
								parse_error_fatal(core, token_source(core, token), CompileError::ParseSliceUnexpectedToken);
						}

						const AstBuilderToken slice_token = push_node(core, stack.operand_tokens[stack.operand_count - 1], source_id, flags, AstTag::OpSliceOf);

						stack.operand_tokens[stack.operand_count - 1] = slice_token;
					}
					else
					{
						parse_error_fatal(core, token_source(core, token), CompileError::ParseArrayIndexUnexpectedToken);
					}
				}
			}
			else  if (token.tag == Token::KwdCatch)
			{
				AstFlag flags = AstFlag::EMPTY;

				pop_to_precedence(core, &stack, 1, true);

				skip(core);

				token = peek(core);

				if (is_kwd_definition_start(token) || peek_n(core, 1).tag == Token::ThinArrowR)
				{
					flags |= AstFlag::Catch_HasDefinition;

					parse_definition(core, true, true, false, nullptr);

					token = next(core);

					if (token.tag != Token::ThinArrowR)
						parse_error_fatal(core, token_source(core, token), CompileError::ParseCatchMissingThinArrowRightAfterDefinition);
				}

				parse_expr(core, false);

				const AstBuilderToken catch_token = push_node(core, stack.operand_tokens[stack.operand_count - 1], source_id, flags, AstTag::Catch);

				stack.operand_tokens[stack.operand_count - 1] = catch_token;
			}
			else if (token.tag == Token::OpMemberOrRef)
			{
				pop_to_precedence(core, &stack, 1, true);

				skip(core);

				token = peek(core);

				const IdentifierId identifier_id = token_identifier(core, token, CompileError::ParseMemberUnexpectedToken);

				const AstBuilderToken member_token = push_node(core, stack.operand_tokens[stack.operand_count - 1], source_id, AstFlag::EMPTY, AstMemberData{ identifier_id });

				stack.operand_tokens[stack.operand_count - 1] = member_token;
			}
			else if (token.tag == Token::KwdImpl)
			{
				AstFlag flags = AstFlag::EMPTY;

				pop_to_precedence(core, &stack, 9, true);

				skip(core);

				parse_expr(core, false);

				token = next(core);

				if (token.tag != Token::CurlyL)
					parse_error_fatal(core, token_source(core, token), CompileError::ParseImplExpectOpeningCurly);

				while (true)
				{
					token = peek(core);

					if (token.tag == Token::CurlyR)
						break;

					parse_definition(core, true, false, false, nullptr);
				}

				const AstBuilderToken impl_token = push_node(core, stack.operand_tokens[stack.operand_count - 1], source_id, flags, AstImplData{ none<ClosureListId>() });

				stack.operand_tokens[stack.operand_count - 1] = impl_token;
			}
			else // Binary operator
			{
				const u8 token_ordinal = static_cast<u8>(token.tag);

				const u8 lo_ordinal = static_cast<u8>(Token::OpMulOrTypPtr);

				const u8 hi_ordinal = static_cast<u8>(Token::OpSetShr);

				if (token_ordinal < lo_ordinal || token_ordinal > hi_ordinal || (!allow_complex && token.tag == Token::OpSet))
					break;

				const OperatorDesc op = BINARY_OPERATOR_DESCS[token_ordinal - lo_ordinal];

				push_operator(core, &stack, { op, source_id });

				expecting_operand = op.is_binary;
			}
		}

		skip(core);

		token = peek(core);
	}

	return pop_remaining(core, &stack);
}

static AstBuilderToken parse_file(CoreData* core) noexcept
{
	AstBuilderToken first_child_token = AstBuilderToken::NO_CHILDREN;

	u32 member_count = 0;

	while (true)
	{
		const SourcedToken token = peek(core);

		if (is_kwd_definition_start(token))
		{
			const AstBuilderToken curr_token = parse_definition(core, true, false, false, nullptr);

			if (first_child_token == AstBuilderToken::NO_CHILDREN)
				first_child_token = curr_token;

			member_count += 1;
		}
		else if (token.tag == Token::END_OF_SOURCE)
		{
			break;
		}
		else
		{
			// Only definitions are legal at a file's top-level. If we end up
			// encountering something else, we log an error and try to parse
			// on, treating it as an expression.

			parse_error_continuable(core, token_source(core, token), CompileError::ParseUnexpectedTopLevelExpr);

			core->parser.suppress_errors = true;

			const AstBuilderToken curr_token = parse_expr(core, true);

			core->parser.suppress_errors = false;

			if (first_child_token == AstBuilderToken::NO_CHILDREN)
				first_child_token = curr_token;
		}
	};

	return push_node(core, first_child_token, SourceId{ core->parser.source_id_base }, AstFlag::EMPTY, AstFileData{ member_count });
}



INTERNAL bool parser_validate_config([[maybe_unused]] const Config* config, [[maybe_unused]] PrintSinkHandle sink) noexcept
{
	return true;
}

INTERNAL MemoryRequirements parser_memory_requirements([[maybe_unused]] const Config* config) noexcept
{
	MemoryRequirements reqs;
	reqs.count = 1;
	reqs.ranges[0].size = TOKENS_RESERVE;
	reqs.ranges[0].max_offset = UINT64_MAX; 

	return reqs;
}

INTERNAL void parser_init(CoreData* core, MemoryAllocation allocation) noexcept
{
	core->parser.tokens.init(allocation.ranges[0]);

	for (const AttachmentRange keyword : KEYWORDS)
		identifier_set_attachment(core, keyword.range(), keyword.attachment());
}

INTERNAL void parser_cleanup(CoreData* core) noexcept
{
	(void) core;
}



INTERNAL Maybe<AstNode*> parse(CoreData* core, Range<char8> content, SourceId source_id_base, bool is_std) noexcept
{
	ASSERT_OR_IGNORE(content.count() != 0 && content.end()[-1] == '\0');

	jmp_buf error_jump_buffer;

	core->parser.begin = content.begin();
	core->parser.end = content.end() - 1;
	core->parser.curr_token = core->parser.tokens.begin();
	core->parser.prev_token_end = content.begin();
	core->parser.source_id_base = static_cast<u32>(source_id_base);
	core->parser.is_std = is_std;
	core->parser.has_errors = false;
	core->parser.suppress_errors = false;
	core->parser.error_jump_buffer = &error_jump_buffer;

	if (setjmp(error_jump_buffer) != 0)
	{
		core->parser.tokens.reset(1 << 17);

		return none<AstNode*>();
	}

	tokenize(core, content.begin());

	if (core->parser.has_errors)
	{
		core->parser.tokens.reset(1 << 17);

		return none<AstNode*>();
	}

	parse_file(core);

	core->parser.tokens.reset(1 << 17);

	if (core->parser.has_errors)
		return none<AstNode*>();

	AstNode* const root = complete_ast(core);

	return some(root);
}
