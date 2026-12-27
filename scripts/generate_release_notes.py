#!/usr/bin/env python3
"""Generate GitHub release notes from git history, optionally via an LLM."""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import urllib.error
import urllib.request
from pathlib import Path


def git(*args: str) -> str:
    return subprocess.check_output(["git", *args], text=True).strip()


def collect_commits(previous_tag: str | None) -> str:
    rev_range = f"{previous_tag}..HEAD" if previous_tag else "HEAD"
    log = git("log", "--no-merges", "--pretty=format:%h %s%n%b", rev_range)
    return log.strip()


GREETING = "Happy building!"


def fallback_notes(commits: str) -> str:
    lines = ["## Changes", ""]
    for line in commits.splitlines():
        if line.strip():
            lines.append(f"- {line.strip()}")
    lines.extend(["", GREETING])
    return "\n".join(lines) + "\n"


def build_prompt(version: str, previous_tag: str | None, commits: str) -> str:
    previous = previous_tag or "the previous release"
    return (
        f"Write GitHub release notes in Markdown for version v{version} "
        f"of the Firmngin Arduino library (ESP32 IoT library).\n"
        f"Compare against {previous}.\n\n"
        "Requirements:\n"
        "- Write everything in English.\n"
        "- Start with a short summary paragraph (max 3 sentences).\n"
        "- Group changes under headings like Features, Fixes, Other.\n"
        "- Use concise bullet points written for library users.\n"
        "- Do not invent changes that are not in the commits.\n"
        "- Do not include commit hashes.\n"
        f'- End the notes with a short friendly greeting line: "{GREETING}"\n'
        "- Output only the Markdown, no code fences.\n\n"
        f"Commits:\n{commits}\n"
    )


def call_openai(url: str, token: str, model: str, prompt: str) -> str:
    endpoint = url.rstrip("/")
    if not endpoint.endswith("/chat/completions"):
        endpoint = endpoint + "/chat/completions"
    body = json.dumps(
        {
            "model": model,
            "messages": [{"role": "user", "content": prompt}],
            "temperature": 0.3,
        }
    ).encode()
    req = urllib.request.Request(
        endpoint,
        data=body,
        headers={
            "Content-Type": "application/json",
            "Authorization": f"Bearer {token}",
        },
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=60) as resp:
        data = json.loads(resp.read().decode())
    return data["choices"][0]["message"]["content"].strip()


def call_anthropic(url: str, token: str, model: str, prompt: str) -> str:
    endpoint = url.rstrip("/")
    if not endpoint.endswith("/messages"):
        endpoint = endpoint + "/v1/messages"
    body = json.dumps(
        {
            "model": model,
            "max_tokens": 2048,
            "messages": [{"role": "user", "content": prompt}],
        }
    ).encode()
    req = urllib.request.Request(
        endpoint,
        data=body,
        headers={
            "Content-Type": "application/json",
            "x-api-key": token,
            "anthropic-version": "2023-06-01",
        },
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=60) as resp:
        data = json.loads(resp.read().decode())
    parts = [block["text"] for block in data.get("content", []) if block.get("type") == "text"]
    return "\n".join(parts).strip()


def generate_notes(version: str, previous_tag: str | None, commits: str) -> str:
    url = os.environ.get("LLM_API_URL", "").strip()
    token = os.environ.get("LLM_AUTH_TOKEN", "").strip()
    model = os.environ.get("LLM_MODEL", "").strip()
    use_anthropic = os.environ.get("LLM_USE_ANTHROPIC", "").strip().lower() in (
        "1",
        "true",
        "yes",
    )
    if not (url and token and model and commits):
        return fallback_notes(commits)

    prompt = build_prompt(version, previous_tag, commits)
    try:
        if use_anthropic:
            notes = call_anthropic(url, token, model, prompt)
        else:
            notes = call_openai(url, token, model, prompt)
        return notes if notes else fallback_notes(commits)
    except (urllib.error.URLError, KeyError, IndexError, json.JSONDecodeError, ValueError) as exc:
        print(f"AI release notes failed, using commit list: {exc}", file=sys.stderr)
        return fallback_notes(commits)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", required=True)
    parser.add_argument("--previous-tag", default="")
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    commits = collect_commits(args.previous_tag or None)
    if not commits:
        commits = "No commits recorded."
    notes = generate_notes(args.version, args.previous_tag or None, commits)
    Path(args.output).write_text(notes + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
