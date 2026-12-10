"""Stop a workflow before GitHub can create an unprotected release environment."""

import json
import os
import subprocess


def read_settings(path):
    try:
        return json.loads(subprocess.check_output(["gh", "api", path], text=True))
    except (subprocess.CalledProcessError, json.JSONDecodeError):
        raise SystemExit("::error::Release is paused until the protected release environment can be verified.")


endpoint = f"repos/{os.environ['GITHUB_REPOSITORY']}/environments/release"
owner = os.environ["GITHUB_REPOSITORY_OWNER"]
environment = read_settings(endpoint)
reviewers = [
    reviewer
    for rule in environment["protection_rules"]
    if rule["type"] == "required_reviewers"
    for reviewer in rule["reviewers"]
]
if (
    len(reviewers) != 1
    or reviewers[0]["type"] != "User"
    or reviewers[0]["reviewer"]["login"].casefold() != owner.casefold()
):
    raise SystemExit(f"::error::Release is paused until {owner} is the required reviewer of the release environment.")
if not (environment["deployment_branch_policy"] or {}).get("custom_branch_policies"):
    raise SystemExit("::error::Select only the main branch in the release environment's deployment policies.")

policies = read_settings(f"{endpoint}/deployment-branch-policies")
branches = [(policy["type"], policy["name"]) for policy in policies["branch_policies"]]
if policies["total_count"] != 1 or branches != [("branch", "main")]:
    raise SystemExit("::error::Select only the main branch in the release environment's deployment policies.")
