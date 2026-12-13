package com.termux.x11;

public final class CombatAssistCheck {
    public static void main(String[] args) {
        int aim = 320 | (256 << 10);
        int enemy = aim | (1 << 20);
        assert !CombatAssist.valid(-1) && !CombatAssist.valid(1 << 20);
        assert CombatAssist.x(enemy) == 320 && CombatAssist.y(enemy) == 256;
        CombatAssist supplies = new CombatAssist(true, true, false, 0, 900);
        assert supplies.request == 7;
        assert supplies.decide(enemy, 0) == 0 && supplies.decide(enemy, 1000) == 0;
        CombatAssist mage = new CombatAssist(false, true, false, 0x85, 900);
        assert mage.request == 10;
        assert mage.decide(aim, 0) == 0;
        assert mage.decide(aim, 500) == 0;
        assert mage.decide(enemy, 1000) == 1;
        assert mage.decide(enemy, 1600) == 0;
        assert mage.decide(enemy, 1900) == 3;
        assert mage.decide(enemy, 2800) == 8;
        assert mage.decide(0, 3000) == 0;
        assert mage.decide(enemy, 4000) == 0;
        assert mage.decide(enemy, 4300) == 1;
        CombatAssist mixed = new CombatAssist(true, true, true, 2, 500);
        assert mixed.request == 11;
        assert mixed.decide(enemy, 100) == 0;
        assert mixed.decide(enemy, 500) == 2;
        assert mixed.decide(enemy + 100, 1000) == 0;
        assert mixed.decide(enemy + 100, 1300) == CombatAssist.ATTACK;
        assert mixed.decide(enemy + 100, 1800) == 2;
        CombatAssist basic = new CombatAssist(false, false, true, 0, 900);
        assert basic.request == 8;
        assert basic.decide(aim, 0) == 0 && basic.decide(enemy, 300) == CombatAssist.ATTACK;
    }
}
