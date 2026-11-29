#include "diag.hpp"

#include "../infra/types.hpp"
#include "../infra/range.hpp"
#include "../infra/minos/minos.hpp"
#include "../core/core.hpp"

static s64 print_node_header(PrintSinkHandle sink, CoreData* core, const AstNode* node, s32 depth, bool is_resolved) noexcept
{
	s64 total_written = print_noflush(sink, "%[< %]%", "", (depth + 1) * 2, tag_name(node->tag));

	if (total_written < 0)
		return -1;

	if (node->tag == AstTag::Identifier)
	{
		const AstIdentifierData* const attach = attachment_of<AstIdentifierData>(node);

		IdentifierId identifier_id;

		if (is_resolved)
		{
			AstNode* const definition = ast_node_from_id(core, attach->definition_id);

			AstDefinitionData* const definition_attach = attachment_of<AstDefinitionData>(definition);

			identifier_id = definition_attach->identifier_id;
		}
		else
		{
			identifier_id = attach->identifier_id;
		}

		const Range<char8> name = identifier_name_from_id(core, identifier_id);

		s64 written = print_noflush(sink, " [% | ", name);

		if (written < 0)
			return -1;

		total_written += written;

		ASSERT_OR_IGNORE(is_resolved == (attach->binding.kind != NameBindingKind::INVALID));

		if (!is_resolved)
			written = print_noflush(sink, "-]");
		else if (attach->binding.kind == NameBindingKind::Global)
			written = print_noflush(sink, "g%]", attach->binding.global.rank);
		else if (attach->binding.kind == NameBindingKind::Scoped)
			written = print_noflush(sink, "s%@%]", attach->binding.scoped.rank, attach->binding.scoped.out);
		else if (attach->binding.kind == NameBindingKind::Closed)
			written = print_noflush(sink, "c%]", attach->binding.closed.rank_in_closure);
		else
			ASSERT_UNREACHABLE;

		if (written < 0)
			return -1;

		total_written += written;
	}
	else if (node->tag == AstTag::Definition || node->tag == AstTag::Member || node->tag == AstTag::ImpliedMember)
	{
		IdentifierId identifier_id;

		if (node->tag == AstTag::Definition)
			identifier_id = attachment_of<AstDefinitionData>(node)->identifier_id;
		else if (node->tag == AstTag::Member)
			identifier_id = attachment_of<AstMemberData>(node)->identifier_id;
		else
			identifier_id = attachment_of<AstImpliedMemberData>(node)->identifier_id;

		const Range<char8> name = identifier_name_from_id(core, identifier_id);

		const s64 written = print_noflush(sink, " [%]", name);

		if (written < 0)
			return -1;

		total_written += written;
	}
	else if (node->tag == AstTag::LitInteger)
	{
		s64 value;

		if (!s64_from_comp_integer(attachment_of<AstLitIntegerData>(node)->value, 64, &value))
			value = 0; // TODO: Print something nicer here.

		const s64 written = print_noflush(sink, " [%]", value);

		if (written < 0)
			return -1;

		total_written += written;
	}

	const s64 written = print_noflush(sink, " {%\n", has_children(node) ? "" : "}");

	if (written < 0)
		return -1;

	total_written += written;

	return total_written;
}

INTERNAL s64 diag::print_ast(PrintSinkHandle unbuffered_sink, CoreData* core, AstNode* root, bool is_resolved) noexcept
{
	char8 buffer[16384];
	PrintSink buffered_sink = print_make_buffered_sink(unbuffered_sink, MutRange{ buffer });

	AstPreorderIterator it = preorder_ancestors_of(root);

	s32 prev_depth = -1;

	s64 total_written = print_node_header(&buffered_sink, core, root, -1, is_resolved);

	if (total_written < 0)
		return -1;

	while (has_next(&it))
	{
		const AstIterationResult result = next(&it);

		while (prev_depth >= static_cast<s32>(result.depth))
		{
			const s64 written = print_noflush(&buffered_sink, "%[< %]}\n", "", (prev_depth + 1) * 2);

			if (written < 0)
				return -1;

			total_written += written;

			prev_depth -= 1;
		}

		prev_depth = result.depth;

		const s64 written = print_node_header(&buffered_sink, core, result.node, result.depth, is_resolved);

		if (written < 0)
			return -1;

		total_written += written;

		if (!has_children(result.node))
			prev_depth -= 1;
	}

	while (prev_depth != -1)
	{
		const s64 written = print_noflush(&buffered_sink, "%[< %]}\n", "", (prev_depth + 1) * 2);

		if (written < 0)
			return -1;

		total_written += written;

		prev_depth -= 1;
	}

	// Flush with the last print.
	const s64 written = print(&buffered_sink, "}\n\n");

	if (written < 0)
		return -1;

	total_written += written;

	return total_written;
}
