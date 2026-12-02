import argparse
import json
import socket
import sys
import urllib.error
import urllib.request
from pathlib import Path
from jsonschema import ValidationError, validate

SCHEMA_PATH = Path(__file__).parent / "schemas" / "patch_proposal.schema.json"
SYSTEM_PROMPT_PATH = Path(__file__).parent / "prompts" / "system.txt"


def _load_schema() -> dict:
    return json.loads(SCHEMA_PATH.read_text(encoding="utf-8"))


def validate_proposal(
    proposal: dict,
    expected_struct: str | None = None,
    allowed_fields: set[str] | None = None,
    allowed_evidence_ids: set[int] | None = None,
) -> None:
    schema = _load_schema()
    validate(instance=proposal, schema=schema)
    if expected_struct and proposal["target_struct"] != expected_struct:
        raise ValidationError(
            f"target_struct '{proposal['target_struct']}' != '{expected_struct}'"
        )
    if allowed_evidence_ids:
        for eid in proposal["evidence_ids"]:
            if eid not in allowed_evidence_ids:
                raise ValidationError(f"Unknown evidence_id {eid}")
    for op in proposal["operations"]:
        if op["op"] == "align_field":
            if "alignment" not in op or op["alignment"] not in (64, 128):
                raise ValidationError("align_field requires alignment in {64, 128}")
        else:
            if "alignment" in op:
                raise ValidationError(f"{op['op']} must not specify alignment")
        if allowed_fields:
            for fname in op["fields"]:
                if fname not in allowed_fields:
                    raise ValidationError(f"Unknown field '{fname}'")


def _port_open(host: str, port: int) -> bool:
    try:
        with socket.create_connection((host, port), timeout=0.25):
            return True
    except OSError:
        return False


def request_plan(
    finding_json: str,
    struct_source: str,
    port: int = 8080,
    model: str = "qwen3:4b",
    ollama_port: int = 11434,
) -> dict:
    system_prompt = SYSTEM_PROMPT_PATH.read_text(encoding="utf-8").strip()
    schema = _load_schema()

    expected_struct = None
    allowed_fields = None
    allowed_eids = None
    try:
        f_obj = json.loads(finding_json)
        if isinstance(f_obj, dict):
            expected_struct = f_obj.get("struct")
            if isinstance(f_obj.get("id"), int):
                allowed_eids = {f_obj["id"]}
            if isinstance(f_obj.get("fields"), list):
                allowed_fields = {
                    fld["name"] for fld in f_obj["fields"] if isinstance(fld, dict) and "name" in fld
                }
    except json.JSONDecodeError:
        pass

    user_msg = (
        "Rules: false_sharing -> align_field (alignment 64 or 128); "
        "hot_cold -> split_hot_cold (no alignment); "
        "aos_soa -> aos_to_soa (no alignment).\n\n"
        f"Finding:\n{finding_json}\n\nSource:\n{struct_source}"
    )

    use_llama_server = _port_open("127.0.0.1", port)
    if use_llama_server:
        url = f"http://127.0.0.1:{port}/v1/chat/completions"
        payload = {
            "model": model,
            "messages": [
                {"role": "system", "content": system_prompt},
                {"role": "user", "content": user_msg},
            ],
            "temperature": 0,
            "seed": 42,
            "max_tokens": 1024,
            "chat_template_kwargs": {"enable_thinking": False},
            "response_format": {"type": "json_object"},
        }
    else:
        url = f"http://127.0.0.1:{ollama_port}/api/chat"
        payload = {
            "model": model,
            "messages": [
                {"role": "system", "content": system_prompt},
                {"role": "user", "content": user_msg},
            ],
            "think": False,
            "format": schema,
            "stream": False,
            "options": {
                "temperature": 0,
                "seed": 42,
                "num_predict": 1024,
            },
        }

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
                if use_llama_server:
                    content = body["choices"][0]["message"]["content"]
                else:
                    content = body["message"]["content"]
                proposal = json.loads(content)
                validate_proposal(proposal, expected_struct, allowed_fields, allowed_eids)
                return proposal
        except (urllib.error.URLError, json.JSONDecodeError, ValidationError, KeyError, TimeoutError) as e:
            last_err = e
    raise RuntimeError(f"Failed to obtain valid patch proposal: {last_err}")


def main() -> int:
    parser = argparse.ArgumentParser(description="CacheSculptor local LLM patch planner")
    parser.add_argument("positional", nargs="*", help="<finding.json> <struct_source.cpp>")
    parser.add_argument("--input", help="Combined JSON input {finding, source} from sculpt optimize")
    parser.add_argument("--output", help="Output JSON file path")
    parser.add_argument("--model", default="qwen3:4b", help="Local model name (default: qwen3:4b)")
    parser.add_argument("--port", type=int, default=8080, help="llama-server port (default: 8080)")
    parser.add_argument("--ollama-port", type=int, default=11434, help="Ollama port (default: 11434)")
    args = parser.parse_args()

    if args.input:
        req_data = json.loads(Path(args.input).read_text(encoding="utf-8"))
        finding_json = json.dumps(req_data["finding"])
        struct_source = req_data["source"]
    elif len(args.positional) >= 2:
        finding_json = Path(args.positional[0]).read_text(encoding="utf-8")
        struct_source = Path(args.positional[1]).read_text(encoding="utf-8")
    else:
        parser.print_usage(sys.stderr)
        return 4

    plan = request_plan(
        finding_json,
        struct_source,
        port=args.port,
        model=args.model,
        ollama_port=args.ollama_port,
    )
    dumped = json.dumps(plan, indent=2)
    if args.output:
        Path(args.output).write_text(dumped + "\n", encoding="utf-8")
    else:
        print(dumped)
    return 0


if __name__ == "__main__":
    sys.exit(main())
