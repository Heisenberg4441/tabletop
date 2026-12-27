#!/usr/bin/env python3
import concurrent.futures
import json
import subprocess
import sys

process = subprocess.Popen(sys.argv[1:], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8")

def call(game, action="state", *, reject=False, **parameters):
    print(f"Engine: {game}/{action}", flush=True)
    request = {"game": game, "action": action, **parameters}
    process.stdin.write(json.dumps(request) + "\n")
    process.stdin.flush()
    with concurrent.futures.ThreadPoolExecutor(max_workers=1) as executor:
        try:
            line = executor.submit(process.stdout.readline).result(timeout=120)
        except concurrent.futures.TimeoutError:
            process.kill()
            raise RuntimeError(f"Timed out at {game}/{action}")
    response = json.loads(line)
    if reject:
        assert response["ok"] is False
        return
    if not response.get("ok"):
        raise RuntimeError(f"{game}/{action}: {response}")
    return response

try:
    solitaire = call("solitaire", "new", dealNumber=42)
    assert len(solitaire["state"]["tableau"]) == 7
    call("solitaire", "draw")
    assert call("solitaire", "undo")["state"] == solitaire["state"]
    call("solitaire", "click", target="tableau", column=7)
    call("solitaire", "click", target="tableau", column=0, depth=-1)
    call("solitaire", "new", drawCount=3)
    for _ in range(8):
        drawn = call("solitaire", "draw")
    assert len(drawn["state"]["waste"]) == 24
    assert len(call("solitaire", "recycle")["state"]["stock"]) == 24
    call("solitaire", "restore", saved=None, reject=True)

    blackjack = call("blackjack", "new", decks=6, seed=42)
    call("blackjack", "bet", amount=25)
    call("blackjack", "deal")
    for _ in range(20):
        state = call("blackjack")
        if state.get("needsAdvance"):
            call("blackjack", "advance")
        elif state["phase"] == "insurance":
            call("blackjack", "insurance", take=False)
        elif state["phase"] == "playerTurn":
            call("blackjack", "stand")
        else:
            break

    assert state["phase"] == "settled"
    assert call("blackjack", "rebet")["pendingBet"] == 25
    assert call("blackjack", "deal")["phase"] == "dealing"

    durak = call("durak", "new", players=2, variant="podkidnoy", seed=42)
    assert len(durak["state"]["hands"][0]) == 6
    if durak["state"]["actor"] != 0:
        durak = call("durak", "bot")
    for seed in range(32):
        durak = call("durak", "new", players=2, seed=seed)
        if durak["state"]["actor"] != 0:
            durak = call("durak", "bot")
        defence = next((a["defend"] for a in durak["legalActions"] if "defend" in a), None)
        if defence:
            call("durak", "play", kind="defend", card=defence["_0"]["code"], on=defence["on"]["code"])
            break
    else:
        raise AssertionError("No playable defence")

    poker = call("poker", "new", opponents=2, seed=42)
    assert len(poker["state"]["players"]) == 3
    assert poker["street"] == poker["state"]["street"] == 0
    for _ in range(20):
        state = call("poker")
        if state["phase"] == "streetComplete":
            call("poker", "advance")
        elif state.get("options", {}).get("seat") == 0:
            action = "check" if state["options"]["canCheck"] else "call"
            call("poker", "play", kind=action)
        elif state["phase"] == "betting":
            call("poker", "bot")
        else:
            break

    assert state["phase"] in ("betweenHands", "gameOver"), state["phase"]
    assert state["result"]
    pool = call("pool", "new", mode="eightBall")
    assert len(pool["state"]["table"]["balls"]) == 16
    call("pool", "shoot", aim=0, power=0.05, record=False)
    call("pool", "new", mode="eightBall")
    call("pool", "shoot", aim=0, power=0.7, record=False)
    call("pool", "new", mode="eightBall")
    shot = call("pool", "shoot", aim=0, power=0.7)
    assert "replay" in shot and shot["replay"]["tracks"]
    for game in ["solitaire", "blackjack", "durak", "poker", "pool"]:
        # GNOME/KDE use a string to preserve unsigned Swift seeds with JSON-GLib.
        for as_text in [False, True]:
            initial = call(game, "new", seed="18446744073709551614", saveAsText=as_text)
            assert isinstance(initial["saved"], str) == as_text
            restored = call(game, "restore", saved=initial["saved"])
            assert restored["state"] == initial["state"], game
    print("Engine smoke passed: all five games and pool replay.")
finally:
    process.kill()
    process.wait()
