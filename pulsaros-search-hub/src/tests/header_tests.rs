use super::*;

#[test]
fn buttons_emerge_in_turn_and_settle_in_their_slots() {
    assert!(emerge(0.0, 0).is_none() && emerge(STAGGER_MS, 1).is_none());
    for i in 0..BAR_BUTTONS.len() {
        let slot = PILL_GAP + (BUTTON_SIZE + MODE_GAP) * i as f64;
        assert_eq!(emerge(REVEAL_MS, i), Some((slot, BUTTON_SIZE, 1.0)));
        for ms in 0..=REVEAL_MS as u32 {
            if let Some((x, size, _)) = emerge(ms as f64, i) {
                // The spring may pass the slot a little, never by a whole gap and a half.
                assert!(x >= 0.0 && size <= BUTTON_SIZE && x <= slot + 1.5 * MODE_GAP);
            }
        }
    }
}
