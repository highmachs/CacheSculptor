import json
import sys
import urllib.request
import urllib.error
from pathlib import Path
from jsonschema import validate, ValidationError

SCHEMA_PATH = Path(__file__).parent / "schemas" / "patch_proposal.schema.json"
SYSTEM_PROMPT_PATH = Path(__file__).parent / "prompts" / "system.txt"


def validate_proposal(proposal: dict) -> None:
    schema = json.loads(SCHEMA_PATH.read_text(encoding="utf-8"))
    validate(instance=proposal, schema=schema)
    for op in proposal["operations"]:
        if op["op"] == "align_field":
            if "alignment" not in op or op["alignment"] not in (64, 128):
                raise ValidationError("align_field requires alignment in {64, 128}")
        else:
            if "alignment" in op:
                raise ValidationError(f"{op['op']} must not specify alignment")


def request_plan(finding_json: str, struct_source: str, port: int = 8080) -> dict:
    system_prompt = SYSTEM_PROMPT_PATH.read_text(encoding="utf-8").strip()
    payload = {
        "model": "qwen3.5-4b",
        "messages": [
            {"role": "system", "content": system_prompt},
            {"role": "user", "content": f"Finding:\n{finding_json}\n\nSource:\n{struct_source}"},
        ],
        "temperature": 0,
        "seed": 42,
        "max_tokens": 1024,
        "chat_template_kwargs": {"enable_thinking": False},
        "response_format": {"type": "json_object"},
    }
    url = f"http://127.0.0.1:{port}/v1/chat/completions"
    req = urllib.request.Request(
        url,
        data=json.dumps(payload).encode("utf-8"),
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    last_err = None
    for _ in range(3):
        try:
            with urllib.request.urlopen(req, timeout=30) as resp:
                body = json.loads(resp.read().decode("utf-8"))
                content = body["choices"][0]["message"]["content"]
                proposal = json.loads(content)
                validate_proposal(proposal)
                return proposal
        except (urllib.error.URLError, json.JSONDecodeError, ValidationError, KeyError) as e:
            last_err = e
    raise RuntimeError(f"Failed to obtain valid patch proposal: {last_err}")


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print("Usage: patch_generator.py <finding.json> <struct_source.cpp>", file=sys.stderr)
        sys.exit(4)
    finding = Path(sys.argv[1]).read_text(encoding="utf-8")
    source = Path(sys.argv[2]).read_text(encoding="utf-8")
    plan = request_plan(finding, source)
    print(json.dumps(plan, indent=2))
