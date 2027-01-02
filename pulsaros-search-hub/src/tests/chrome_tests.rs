use super::glass_listed;

#[test]
fn either_glass_id_counts_unless_disabled() {
    for id in ["liquid-glass@thinkingcoding1231.gmail.com", "pulsaros-liquid-glass@inled.es"] {
        assert!(glass_listed(&[id], &[]));
        assert!(!glass_listed(&[id], &[id]));
    }
    assert!(!glass_listed(&["blur-my-shell@aunetx"], &[]));
}
