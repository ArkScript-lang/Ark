#include <boost/ut.hpp>
#include <TestsHelper.hpp>

#include <filesystem>

#include <Ark/Ark.hpp>

using namespace boost;

ut::suite<"Examples"> examples_suite = [] {
    using namespace ut;

    "[compile and run examples]"_test = [] {
        for (const auto& entry : std::filesystem::directory_iterator(ARK_TESTS_ROOT "examples"))
        {
            if (entry.path().extension() != ".ark")
                continue;

            auto path = entry.path().generic_string();
            auto stem = entry.path().stem().generic_string();

            should("run " + stem + " example") = [&] {
                Ark::State state({ lib_path });
                state.setArgs({});

                bool ok = false;

                try
                {
                    ok = mut(state).doFile(path);
                    expect(ok) << "compilation failed";
                }
                catch (const Ark::CodeError&)
                {
                    expect(false) << "encountered an exception while compiling";
                }

                if (ok)
                {
                    Ark::VM vm(state);
                    should("return exit code 0") = [&] {
                        expect(mut(vm).run() == 0_i);
                    };
                }
            };
        }
    };
};
