/**
 * Welcome flow switches (the only place to change what is shown after "Hello").
 *
 * SHOW_FEATURE_SLIDES
 *   false (default): after the Hello animation the "Pulsar OS 2.0" screen is shown,
 *                    with a single "Start using it" button that finishes the welcome.
 *   true:            the original feature slideshow (`modules/features`, ~20 slides)
 *                    is shown instead. The slides, their media and their translations
 *                    are kept in the tree; this flag is all that is needed to bring
 *                    them back (rebuild the package afterwards).
 */
export const SHOW_FEATURE_SLIDES = false;
