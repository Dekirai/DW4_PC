"""Layer arm and grip animation on the imported chr566 takes at bake time."""

import numpy as np


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-10)


def swing(before, after):
    """Shortest rotation from one bone direction to another, per frame."""
    a, b = unit(before), unit(after)
    v = np.cross(a, b)
    k = np.cross(v[:, None, :], np.eye(3)).transpose(0, 2, 1)
    dot = (a*b).sum(axis=1)
    result = np.eye(3) + k + (k @ k) / np.maximum(1 + dot[:, None, None], 1e-8)
    opposite = dot < -0.999999
    if opposite.any():
        start = a[opposite]
        axis = unit(np.cross(start, np.eye(3)[np.abs(start).argmin(axis=1)]))
        result[opposite] = 2 * axis[:, :, None] * axis[:, None, :] - np.eye(3)
    return result


# Each row gives the directions of the upper arm, forearm and weapon in
# actor space. Model +Z faces the target. Directions are for the left hand,
# mirrored for the right. Changes in reach come from the elbow angle.
# The three columns are the resting guard, wind-up and contact poses.
POSES = (
    # Blunt. Carry the head low and outboard, lift and chop.
    (((.65, -1, -.4), (.5, -.8, 1), (.8, -.33, .85)),
     ((.82, .35, -.5), (.25, 1, .1), (.4, 1, -.6)),
     ((.35, -.35, 1), (.05, -.16, 1), (-.36, -.45, 1))),
    # Slash. High guard, draw back and cut across the body.
    (((.42, -1, .1), (.04, .18, 1), (.43, 1, .48)),
     ((1, -.3, -.35), (1, .24, .33), (.95, .63, -.32)),
     ((.42, -.22, 1), (-.65, -.2, 1), (-.88, -.26, 1))),
    # Stab. Point forward at the hip, draw to the waist, then lunge.
    (((.36, -1, -.65), (.35, -.14, 1), (.18, .04, 1)),
     ((.43, -.8, -1), (.15, .16, 1), (.08, .03, 1)),
     ((.24, -.35, 1), (-.11, .04, 1), (-.13, -.05, 1))),
    # Bash. Wide low guard, followed by a rising diagonal.
    (((.85, -.97, .3), (.72, -.7, .82), (.96, -.12, .48)),
     ((.76, -.85, -.54), (.77, -.65, .35), (.82, -.58, .2)),
     ((.68, -.3, .92), (-.4, .58, 1), (-.42, .94, .72))),
    # Shot. Elbows in, raise both muzzles, extend to fire.
    (((.52, -1, .7), (.1, .56, .96), (.16, 1, .42)),
     ((.45, -.85, .5), (-.15, .58, 1), (0, .23, 1)),
     ((.45, -.46, 1), (.12, -.04, 1), (0, 0, 1))),
    # Crush. Knuckles forward, alternating punches.
    (((.98, -.82, .22), (-.08, .42, 1), (.69, .34, 1)),
     ((1, -.55, -.5), (-.15, .3, 1), (.57, .41, 1)),
     ((.24, -.17, 1), (-.1, -.08, 1), (-.15, -.06, 1))),
)


def ease(t, a, b):
    x = np.clip((t-a)/(b-a), 0, 1)
    return x*x*(3-2*x)


def directions(skill, left, action, t, dual=True):
    idle, ready, hit = np.asarray(POSES[skill], dtype=float)
    axes = np.broadcast_to(idle, (len(t), 3, 3)).copy()
    phase = 2*np.pi*t + (0.7 if left else 0)
    # The wrists lag the breath. Walking pumps opposite arms.
    axes[:, 1, 1] += .065*np.sin(phase)
    axes[:, 2, 0] += .044*np.cos(phase)
    if action == "r":
        stride = np.sin(2*np.pi*t) * (-1 if left else 1)
        axes[:, 0, 2] += stride * (.18 if skill == 4 else .48)
        axes[:, 1, 1] += stride * .26
        axes[:, 2, 1] += stride * .14
    elif action in ("a", "b"):
        # Paired melee effects start 10/44, 9/32, 10/27, 9/32 or
        # 11/43 of a cycle apart. Both gun barrels fire on the same tick.
        late = dual and (left != (action == "b"))
        delay = (10/44, 9/32, 10/27, 9/32, 0, 11/43)[skill] if late else 0
        u = t - delay
        pull = ease(u, -.08, .19)
        strike = ease(u, .19, .37)
        recover = ease(u, .5, .96 - delay)
        target = ready + (hit-ready)*strike[:, None, None]
        axes += (target-axes)*(pull*(1-recover))[:, None, None]
        if skill == 4:
            # First visible bolt is 16 ticks into the 37-tick action.
            recoil = ease(u, .45, .52) - ease(u, .52, .69)
            axes[:, 2, 1] += .34*recoil
            axes[:, 1, 1] += .35*recoil
            axes[:, 0, 2] -= .34*recoil
    if not left:
        axes[:, :, 0] *= -1
    return unit(axes)


def arm(pose, bind, ids, left, axes):
    """Swing the two rigid links about their own pivots. Keep cloth hanging."""
    side = "l" if left else "r"
    upper, lower, hand = [ids[f"J_{part}_{side}"] for part in ("arm", "elbow", "wrist")]
    def point(i):
        return pose[:, i] @ bind[i, :, 3]

    shoulder, elbow, wrist = [point(i) for i in (upper, lower, hand)]
    up, fore = elbow - shoulder, wrist - elbow
    to_elbow = shoulder + axes[:, 0]*np.linalg.norm(up, axis=1, keepdims=True)
    to_wrist = to_elbow + axes[:, 1]*np.linalg.norm(fore, axis=1, keepdims=True)
    def turn(bones, angles, old, new):
        changed = angles[:, None] @ pose[:, bones]
        changed[:, :, :, 3] += (new - (angles @ old[:, :, None])[:, :, 0])[:, None]
        pose[:, bones] = changed

    turn([upper], swing(up, axes[:, 0]), shoulder, shoulder)
    bones = [lower, hand, ids["J_wrist_adjust_"+side], ids["J_sode_adjust_"+side]]
    if not left:
        bones.append(ids["J_weapon"])
    turn(bones, swing(fore, axes[:, 1]), elbow, to_elbow)
    for name, i in ids.items():
        if name.endswith("_"+side) and name.startswith(("J_sodeA", "J_sodeB")):
            anchor = .92 if name.startswith("J_sodeA") else .06
            pose[:, i, :, 3] += (to_wrist-wrist)*anchor + (to_elbow-elbow)*(1-anchor)

    # A virtual joint gives the game a rigid socket. Z is the blade or
    # muzzle direction. Project the cutting edge into its normal plane.
    tip = axes[:, 2]
    side_axis = np.array([1., 0, 0])
    y = unit(np.cross(tip, side_axis))
    x = unit(np.cross(y, tip))
    center = (pose[:, hand] @ np.array([.07518, .151, -.00112, 1.])
              if left else point(ids["J_weapon"]))
    return np.stack((x, y, tip, center), axis=-1)


def add_weapon_takes(clips, names, offsets):
    """Create six single/paired families using the retail skill IDs."""
    ids = {name: i for i, name in enumerate(names)}
    bind = np.linalg.inv(offsets)
    # Append socket columns to every take so their indices stay stable
    # across pose blends. The original joints and mesh weights are unchanged.
    for name, (duration, source) in list(clips.items()):
        sockets = source[:, [ids["J_weapon"], ids["J_wrist_l"]]] @ bind[[ids["J_weapon"], ids["J_wrist_l"]]]
        sockets[:, 1, :, 3] = source[:, ids["J_wrist_l"]] @ np.array([.07518, .151, -.00112, 1.])
        clips[name] = duration, np.concatenate((source, sockets), axis=1)
    for skill in range(6):
        for dual in ([False, True] if skill < 4 else [True]):
            for action, base in zip("irab", ("bn01", "br01", "ba01", "ba02")):
                # The fan sweep turns the shoulders away from the target.
                # Thrusts, punches and shots need a forward-facing torso.
                if skill in (2, 4, 5) and action in "ab":
                    base = "bn01"
                duration, source = clips[base]
                pose = source.copy()
                t = np.linspace(0, 1, len(source))
                for left in range(1 + dual):
                    axes = directions(skill, left, action, t, dual)
                    pose[:, len(names)+left] = arm(pose, bind, ids, left, axes)
                clips[f"w{skill}{int(dual)}{action}"] = duration, pose
    return ["right_grip", "left_grip"]
