# Stamps the firmware with its version and the GitHub repo it updates from.
# CI sets FW_VERSION from the release tag (v1.2.3 -> 1.2.3); GITHUB_REPOSITORY is set by GitHub Actions.
import os
Import("env")

version = os.environ.get("FW_VERSION", "0.0.0-dev").lstrip("v")
repo = os.environ.get("GITHUB_REPOSITORY") or env.GetProjectOption("custom_github_repo", "")

env.Append(CPPDEFINES=[
    ("FW_VERSION", env.StringifyMacro(version)),
    ("GITHUB_REPO", env.StringifyMacro(repo)),
])
print(f"F1 Desk Display firmware {version} (updates from {repo})")
