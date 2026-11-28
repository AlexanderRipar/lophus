#include "core/core.hpp"
#include "diag/diag.hpp"
#include "infra/print/print.hpp"
#include "infra/toml/toml.hpp"

#include <cstdlib>
#include <cstring>

static s32 run_main(s32 argc, const char8** argv) noexcept
{
	if (argc == 2 && strcmp(argv[1], "-help") == 0)
	{
		print_config_help(minos::standard_file_handle(minos::StdFileName::StdOut));

		return EXIT_SUCCESS;
	}
	else if (argc == 3 && strcmp(argv[1] , "-config") == 0)
	{
		Config config;

		PrintSink config_creation_error_sink = print_make_sink(minos::standard_file_handle(minos::StdFileName::StdErr));

		if (!config_from_toml_file(range::from_cstring(argv[2]), &config_creation_error_sink, &config))
			return EXIT_FAILURE;

		CoreData* const core = create_core_data(&config);

		if (run_compilation(core, false))
		{
			print(minos::standard_file_handle(minos::StdFileName::StdErr), "Success\n");

			release_core_data(core);

			return EXIT_SUCCESS;
		}
		else
		{
			print_errors(core);

			print(minos::standard_file_handle(minos::StdFileName::StdErr), "\nFailure\n");

			release_core_data(core);

			return EXIT_FAILURE;
		}
	}
	else
	{
		const char8* const program_name = argc == 0 ? "lophus" : argv[0];

		print(minos::standard_file_handle(minos::StdFileName::StdErr), "Usage: % ( -help | -config <filepath> )\n", program_name);

		return EXIT_FAILURE;
	}
}

s32 main(s32 argc, const char8** argv)
{
	minos::init();

	const s32 exit_code = run_main(argc, argv);

	minos::deinit();

	return exit_code;
}
