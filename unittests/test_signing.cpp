// Signing with a real tool and certificate is tested in tests/cli/test_cli.py.

#include "msi_test.h"

#include "signing.h"

namespace {

class SigningTest : public msi_test::MsiTest {};

}  // namespace

TEST_F(SigningTest, TheCommandNeedsAFile) {
    EXPECT_NE(winstaller::signCommandProblem("signtool sign /a"), "");
    EXPECT_NE(winstaller::signCommandProblem("sign \"{file}"), "");
    EXPECT_EQ(winstaller::signCommandProblem("sign {file}"), "");
}

TEST_F(SigningTest, OwnTestProgramIsNotSigned) {
    EXPECT_FALSE(winstaller::signatureOf(msi_test::thisExecutable()).present);
}

TEST_F(SigningTest, NoMessageShowsTheCommand) {
    winstaller::Signer missing("no-such-tool-here /p secret {file}", "Hello", folder_);
    const std::string notStarted = missing.sign(msi_test::thisExecutable(), "a.exe");
    EXPECT_NE(notStarted.find("can't be started"), std::string::npos) << notStarted;
    EXPECT_EQ(notStarted.find("secret"), std::string::npos);

    winstaller::Signer failing("cmd /c \"echo reason& exit 3\" secret {file}", "Hello", folder_);
    const std::string failed = failing.sign(msi_test::thisExecutable(), "a.exe");
    EXPECT_NE(failed.find("exit code 3"), std::string::npos) << failed;
    EXPECT_NE(failed.find("reason"), std::string::npos) << failed;
    EXPECT_EQ(failed.find("secret"), std::string::npos);
}

TEST_F(SigningTest, SuccessWithoutASignatureIsAnError) {
    winstaller::Signer signer("cmd /c rem {file}", "Hello", folder_);
    EXPECT_NE(signer.sign(msi_test::thisExecutable(), "a.exe").find("has no signature"), std::string::npos);
}

TEST_F(SigningTest, OnlyCopiesAreSigned) {
    winstaller::PackageModel package = model("1.0.0");
    const auto original = package.files[0].disk;
    std::vector<std::string> seen;
    winstaller::Signer signer("cmd /c rem {file}", "Hello", folder_);
    const std::string problem = signer.signPrograms(package, [&](std::size_t, std::size_t total, const std::string& file) {
        seen.push_back(file + " of " + std::to_string(total));
    });
    EXPECT_NE(problem, "");   // the command signs nothing
    EXPECT_EQ(seen, (std::vector<std::string>{original.u8string() + " of 1"}));
    EXPECT_TRUE(msi_test::fs::exists(folder_ / "f1.exe"));
}
