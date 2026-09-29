# 建築・編集のアニメの姿勢（pose_ybot.py に渡す）。参考: docs/Fortnite_プレイヤー視点分析書.md §12.4
# 向きは体から見た方向 (右, 前, 上)。knuckle は小指の付け根 → 人差し指の付け根の向き。
#  右手（鉛筆）: 握りこぶしを縦にして鉛筆の先を上へ → knuckle = 上。
#  左手（設計図）: 手のひらを上・顔の方へ向けて下から支える → knuckle = 外(左)・少し上。

# 持ち物の置き方（手の枠: x = knuckle, y = 指の向き, z = 手のひらの法線。cm・度）
PROPS = {
    'blueprint': {'offset': (-23.0, 6.0, 1.5), 'rot': (0.0, 0.0, 0.0), 'size': (36.0, 26.0, 0.6)},
    'pencil': {'offset': (4.0, 6.0, 0.0), 'rot': (0.0, 90.0, 0.0), 'size': (1.3, 1.3, 16.0)},
}

# 建築の構え（左手の設計図はおへそ〜みぞおち・前腕1本分前・顔へ 45° 起こす。右手の鉛筆は腰〜おへそ・先は上）
#  左手は設計図を手のひらに載せて下から支える（指は前・上へ。手のひらが顔の方を向く）
KN_L = (-1.0, 0.1, 0.2)
STANCE_R = {'uarm': (0.2, -0.02, -1.0), 'farm': (0.25, 1.0, 0.2), 'hand': (0.2, 1.0, 0.05), 'knuckle': (0.0, -0.1, 1.0), 'curl': (60.0, 30.0)}
STANCE_L = {'uarm': (-0.05, 0.2, -1.0), 'farm': (0.3, 1.0, 0.08), 'hand': (0.15, 1.0, 0.55), 'knuckle': KN_L, 'curl': (20.0, 10.0)}
LOW_L = {'uarm': (-0.05, 0.18, -1.0), 'farm': (0.3, 1.0, 0.02), 'hand': (0.15, 1.0, 0.6), 'knuckle': KN_L, 'curl': (20.0, 10.0)}
TORSO_STANCE = {}

POSES = {
    'stance': {'Left': STANCE_L, 'Right': STANCE_R, 'direct': TORSO_STANCE},
    # 持ち替えの最初: 設計図が腰の横に低く出る
    'equip_low': {'Left': {'uarm': (-0.2, 0.1, -1.0), 'farm': (0.1, 0.5, -0.8), 'hand': (0.1, 0.4, -0.9), 'knuckle': (-1.0, 0.2, 0.0), 'curl': (20.0, 10.0)},
                  'Right': STANCE_R, 'direct': TORSO_STANCE},
    # 設計図を右の顔の横へ縦に掲げる（紙面を外へ見せる）
    'equip_raise': {'Left': {'uarm': (0.6, 0.7, -0.15), 'farm': (0.75, 0.35, 0.22), 'hand': (0.3, 0.35, 1.0), 'knuckle': (-1.0, 0.0, 0.1), 'curl': (20.0, 10.0)},
                    'Right': STANCE_R, 'direct': TORSO_STANCE},
    # 置く（正面）: 右手を顔の高さへ上げ、鉛筆の先を前へ
    'place_front': {'Left': STANCE_L, 'direct': TORSO_STANCE,
                    'Right': {'uarm': (0.2, 0.8, -0.45), 'farm': (0.0, 0.7, 0.7), 'hand': (0.0, 0.2, 1.0), 'knuckle': (0.0, 1.0, 0.2), 'curl': (60.0, 30.0)}},
    # 置く（頭上）: 右手を肩〜顔の高さで上へ突き上げ、上体を少し反らす。設計図は少し下がる
    'place_up': {'Left': LOW_L,
                 'Right': {'uarm': (0.3, 0.55, -0.35), 'farm': (0.0, 0.45, 1.0), 'hand': (0.0, 1.0, 0.35), 'knuckle': (0.0, -0.35, 1.0), 'curl': (60.0, 30.0)},
                 'direct': {'Spine2': (8.0, 6.0, 0.0), 'Neck': (6.0, 0.0, 0.0)}},
    # 編集中の構え: 設計図はおへその高さ（構えより少し低い）。右手は設計図の上で待つ
    'edit_stance': {'Left': LOW_L,
                    'Right': {'uarm': (0.18, 0.05, -1.0), 'farm': (0.2, 0.9, 0.55), 'hand': (0.15, 1.0, 0.3), 'knuckle': (0.0, -0.1, 1.0), 'curl': (60.0, 30.0)},
                    'direct': TORSO_STANCE},
    # 編集で突く: 右の前腕を立てて鉛筆を顔の高さへ。上体が少し後ろへ反る
    'edit_tap': {'Left': LOW_L,
                 'Right': {'uarm': (0.15, 0.6, -0.6), 'farm': (-0.05, 0.5, 1.0), 'hand': (0.0, 0.3, 1.0), 'knuckle': (0.0, 1.0, 0.35), 'curl': (60.0, 30.0)},
                 'direct': {'Spine2': (4.0, 6.0, 0.0)}},
}

N_BUILD = "建築の構え（左手に設計図・右手に鉛筆）。Hold: 腕は待機の姿勢を土台にして走っても崩さない。pose_ybot.py + build_poses.py で作成"
CLIPS = {
    'BuildStance': {'duration': 1.0, 'keys': [(0.0, 'stance'), (1.0, 'stance')], 'flat': True,
                    'fadeIn': 0.12, 'fadeOut': 0.15, 'note': N_BUILD},
    'EditStance': {'duration': 1.0, 'keys': [(0.0, 'edit_stance'), (1.0, 'edit_stance')], 'flat': True,
                   'fadeIn': 0.2, 'fadeOut': 0.2, 'note': "編集中の構え（設計図がおへその高さ）"},
    'BuildEquip': {'duration': 0.45, 'keys': [(0.0, 'equip_low'), (0.06, 'equip_raise'), (0.18, 'equip_raise'),
                                              (0.45, 'stance')],
                   'fadeIn': 0.0, 'fadeOut': 0.08, 'note': "建築に持ち替える: 設計図を右の顔の横へ縦に掲げてから構えへ（約0.45秒）"},
    'BuildReturn': {'duration': 0.3, 'keys': [(0.0, 'equip_low'), (0.3, 'stance')],
                    'fadeIn': 0.0, 'fadeOut': 0.08, 'note': "ダッシュをやめた時: 設計図が腰の低い所から構えへ戻る"},
    'BuildPlace': {'duration': 0.4, 'keys': [(0.0, 'stance'), (0.08, 'place_front'), (0.24, 'place_front'), (0.4, 'stance')],
                   'fadeIn': 0.0, 'fadeOut': 0.06, 'note': "置く（正面・足元）: 鉛筆の右手を置く所へ突き出す"},
    'BuildPlaceUp': {'duration': 0.4, 'keys': [(0.0, 'stance'), (0.08, 'place_up'), (0.24, 'place_up'), (0.4, 'stance')],
                     'fadeIn': 0.0, 'fadeOut': 0.06, 'note': "置く（頭上）: 右手を上へ突き上げ、上体を少し反らす"},
    'EditTap': {'duration': 0.28, 'keys': [(0.0, 'edit_stance'), (0.06, 'edit_tap'), (0.16, 'edit_tap'), (0.28, 'edit_stance')],
                'fadeIn': 0.0, 'fadeOut': 0.05, 'note': "編集でマスを突く: 右の前腕を立てて鉛筆を顔の高さへ（約0.28秒）"},
}
