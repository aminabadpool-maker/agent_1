import sys
import json
from pathlib import Path

DB_FILE = Path("tasks.json")


def load_tasks():
    if not DB_FILE.exists():
        return []
    return json.loads(DB_FILE.read_text(encoding="utf-8"))


def save_tasks(tasks):
    DB_FILE.write_text(
        json.dumps(tasks, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )


def parse_index(raw_value, total):
    try:
        idx = int(raw_value) - 1
    except ValueError:
        return None
    if 0 <= idx < total:
        return idx
    return None


def main():
    tasks = load_tasks()
    if len(sys.argv) < 2:
        print("Usage: python tasks.py add <title> | list | done <index> | undone <index> | delete <index>")
        return

    cmd = sys.argv[1]

    if cmd == "add" and len(sys.argv) >= 3:
        title = " ".join(sys.argv[2:]).strip()
        if not title:
            print("Task title cannot be empty.")
            return
        tasks.append({"title": title, "done": False})
        save_tasks(tasks)
        print(f"Added: {title}")

    elif cmd == "list":
        if not tasks:
            print("No tasks yet.")
            return
        for i, t in enumerate(tasks, 1):
            mark = "[x]" if t["done"] else "[ ]"
            print(f"{i}. {mark} {t['title']}")

    elif cmd in ("done", "undone") and len(sys.argv) >= 3:
        idx = parse_index(sys.argv[2], len(tasks))
        if idx is None:
            print("Invalid task number.")
            return
        target_state = cmd == "done"
        tasks[idx]["done"] = target_state
        save_tasks(tasks)
        status_label = "Completed" if target_state else "Reopened"
        print(f"{status_label}: {tasks[idx]['title']}")

    elif cmd == "delete" and len(sys.argv) >= 3:
        idx = parse_index(sys.argv[2], len(tasks))
        if idx is None:
            print("Invalid task number.")
            return
        removed = tasks.pop(idx)
        save_tasks(tasks)
        print(f"Deleted: {removed['title']}")

    else:
        print("Unknown or incomplete command.")


if __name__ == "__main__":
    main()
