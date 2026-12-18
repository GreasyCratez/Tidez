"""Tidez face geometry, shared by the print (face_paint.py), the 3D bake (render_pedal.py) and the skin (make_skin.py).
No dependencies.

Face units = pixels of the flat print at K = 1: 600 wide x 518 tall (the real box's 5.72 x 4.94 in), origin top left.
Positions were measured off the reference photo (briefs/Crossflow-ref/photo_front.jpg) and squared up round the centre
line, so the layout reads like the real panel; the drawing itself is ours.
Model space (Blender): inches, x to the right, y to the back (top of the pedal), z up, origin under the box's centre.
"""
FW, FH = 600, 518
PED_W = 5.72                          # inches across
PED_L = PED_W * FH / FW               # 4.94 deep
PED_H = 1.30                          # box height
UNIT = PED_W / FW                     # inches per face unit
CX = FW / 2.0

# the seven knobs (white domed cap on a black skirt)
KNOBS = {"TremShape": (56, 58), "TremRate": (178, 58), "TremDepth": (300, 58), "ExpOut": (422, 58), "Volume": (544, 58),
         "LfoShape": (118, 194), "LfoRate": (482, 194)}
KNOB_R = 29                           # the skirt's radius (face units); the cap is 0.84 of it
RING_R0, RING_R1 = 35.5, 46.0         # the printed dash ring round a knob

# small red LEDs in a dark bezel
LED_R = 5.2
KNOB_LEDS = {"Rate": (178, 98), "Depth": (300, 98), "Exp": (422, 98)}
FLOW_LEDS = [(263, 194), (288, 194), (312, 194), (337, 194)]
PRESET_LEDS = [(106, 311), (128, 311), (150, 311), (172, 311)]
TRIG_LEDS = [(262, 311), (300, 311), (338, 311), (376, 311)]
SYNC_LEDS = {"Trem": (474, 311), "Lfo": (520, 311)}

# illuminated A / B buttons, small grey buttons
AB = {"A": (231, 194), "B": (369, 194)}
AB_R = 13.0
BTN_R = 8.2
BUTTONS = {"Clear": (300, 231), "Preset": (77, 311), "TrigMode": (225, 311), "TapSync": (428, 311)}

# printed boxes: x0, y0, x1, y1
BOX_ENDPOINTS = (207, 150, 393, 240)
BOX_PRESET = (52, 286, 196, 356)
BOX_TRIG = (204, 286, 396, 356)
BOX_SYNC = (404, 286, 548, 356)

# footswitches and their lamps
FS = {"Bypass": (62, 455), "Trigger": (300, 455), "Tap": (538, 455)}
FS_ROT = {"Bypass": -4.0, "Trigger": 6.0, "Tap": 11.0}
LAMPS = {"Bypass": (69, 386), "Tap": (531, 386)}
LAMP_R = 7.0

WORD_C = (300, 398)                   # the wordmark's centre
# jacks on the back wall: (fraction across, big 1/4" jack?)
JACKS = ((0.292, True), (0.415, True), (0.563, False), (0.703, False), (0.835, False))


def model_xy(u, v):
    """Face units -> model x, y."""
    return (u - FW / 2.0) * UNIT, (FH / 2.0 - v) * UNIT
