import numpy as np
from astropy.io import fits

from fits_viewer import (
    bayer_pattern_from_raw,
    compute_histogram_counts,
    decode_selection,
    display_scale,
    anchor_scroll_fraction,
    image_anchor,
    next_zoom,
    wheel_direction,
    detect_full_scale,
    extract_image_planes,
    fits_header_rows,
    format_metadata_value,
    compute_histogram_map,
    debayer_bayer,
    histogram_bin_ranges,
    normalize_bayer_pattern,
    normalize_for_display,
    reduction_factor,
    resolve_active_area,
    shift_bayer_pattern,
    parse_drop_filename,
    parse_uri_list,
    scale_span,
    robust_range,
    scale_to_display_range,
    tiff_tag_name,
    viewport_box,
    viewport_offset,
)


def test_rggb_decode_keeps_both_green_samples():
    raw = np.array([[10, 20, 30, 40], [50, 60, 70, 80], [90, 100, 110, 120], [130, 140, 150, 160]], dtype=np.float32)
    rgb = debayer_bayer(raw, "RGGB")
    assert rgb.shape == (2, 2, 3)
    np.testing.assert_allclose(rgb[0, 0], [10, 35, 60])
    np.testing.assert_allclose(rgb[1, 1], [110, 135, 160])


def test_bggr_decode_swaps_red_and_blue_positions():
    raw = np.array([[10, 20], [30, 40]], dtype=np.float32)
    np.testing.assert_allclose(debayer_bayer(raw, "BGGR")[0, 0], [40, 25, 10])


def test_normalize_returns_uint8_and_finite_values():
    data = np.array([[0, 63], [64, np.nan]], dtype=np.float32)
    result = normalize_for_display(data)
    assert result.dtype == np.uint8
    assert result.shape == data.shape
    assert np.isfinite(result).all()
    np.testing.assert_array_equal(result, np.array([[0, 0], [1, 0]], dtype=np.uint8))


def test_robust_range_handles_constant_data():
    assert robust_range(np.ones(20)) == (1.0, 2.0)


def test_parse_drop_filename_handles_plain_path():
    assert parse_drop_filename('/tmp/example.fits') == '/tmp/example.fits'


def test_parse_drop_filename_handles_braced_path_with_spaces():
    assert parse_drop_filename('{/tmp/my image.fits}') == '/tmp/my image.fits'


def test_parse_drop_filename_handles_file_uri():
    assert parse_drop_filename('file:///tmp/my%20image.fits') == '/tmp/my image.fits'


def test_parse_drop_filename_returns_first_item_from_tcl_list():
    data = '{/tmp/one file.fits} {/tmp/two file.fits}'
    assert parse_drop_filename(data) == '/tmp/one file.fits'


def test_compute_histogram_map_repeats_gray_counts_into_rgb_columns():
    data = np.array([[0, 63], [64, 16383]], dtype=np.float32)
    histogram_map = compute_histogram_map(data)
    assert set(histogram_map) == {'r', 'g', 'b'}
    assert len(histogram_map['r']) == 256
    assert int(histogram_map['r'].sum()) == 4
    assert histogram_map['r'][0] == 2
    assert histogram_map['r'][1] == 1
    assert histogram_map['r'][255] == 1
    np.testing.assert_array_equal(histogram_map['r'], histogram_map['g'])
    np.testing.assert_array_equal(histogram_map['g'], histogram_map['b'])


def test_compute_histogram_map_returns_rgb_specific_counts():
    data = np.dstack([
        np.zeros((4, 4), dtype=np.float32),
        np.full((4, 4), 64, dtype=np.float32),
        np.full((4, 4), 16383, dtype=np.float32),
    ])
    histogram_map = compute_histogram_map(data)
    assert len(histogram_map['r']) == 256
    assert int(histogram_map['r'].sum()) == 16
    assert int(histogram_map['g'].sum()) == 16
    assert int(histogram_map['b'].sum()) == 16
    assert histogram_map['r'][0] == 16
    assert histogram_map['g'][1] == 16
    assert histogram_map['b'][255] == 16


def test_histogram_bin_ranges_cover_14bit_values():
    ranges = histogram_bin_ranges()
    assert len(ranges) == 256
    assert ranges[0] == (0, 63)
    assert ranges[1] == (64, 127)
    assert ranges[255] == (16320, 16383)


def test_bayer_pattern_from_raw_reads_libraw_grid():
    assert bayer_pattern_from_raw(np.array([[0, 1], [3, 2]]), b'RGBG') == 'RGGB'
    assert bayer_pattern_from_raw(np.array([[2, 1], [3, 0]]), b'RGBG') == 'BGGR'
    assert bayer_pattern_from_raw(np.array([[1, 0], [2, 3]]), b'RGBG') == 'GRBG'


def test_bayer_pattern_from_raw_rejects_non_bayer_sensors():
    assert bayer_pattern_from_raw(None, b'RGBG') is None
    assert bayer_pattern_from_raw(np.array([[0, 1], [2, 3]]), b'RGBE') is None
    assert bayer_pattern_from_raw(np.zeros((6, 6), dtype=int), b'RGBG') is None


def test_scale_to_display_range_maps_white_level_to_14bit_max():
    raw = np.array([[0, 512], [2048, 4095]], dtype=np.uint16)
    scaled = scale_to_display_range(raw, 512, 4095)
    assert scaled.dtype == np.float32
    assert scaled[0, 0] == 0.0  # below black level clips to zero
    assert scaled[0, 1] == 0.0
    np.testing.assert_allclose(scaled[1, 1], 16383.0)


def test_scale_to_display_range_accepts_per_pixel_black_level():
    raw = np.full((2, 2), 1000, dtype=np.uint16)
    black = np.array([[0, 500], [500, 1000]], dtype=np.float32)
    scaled = scale_to_display_range(raw, black, 1500)
    np.testing.assert_allclose(scaled[0, 0], 16383.0 * 1000 / 500)
    np.testing.assert_allclose(scaled[1, 1], 0.0)


def test_scale_to_display_range_survives_degenerate_levels():
    scaled = scale_to_display_range(np.array([[100.0]]), 200, 100)
    np.testing.assert_allclose(scaled, [[0.0]])


def test_normalize_bayer_pattern_falls_back_to_rggb():
    assert normalize_bayer_pattern('gbrg') == 'GBRG'
    assert normalize_bayer_pattern('RG GB') == 'RGGB'
    assert normalize_bayer_pattern('XYZW') == 'RGGB'
    assert normalize_bayer_pattern('') == 'RGGB'


def test_decode_selection_rebuilds_utf8_from_byte_tokens():
    text = 'file:///tmp/a.dng'
    tokens = ' '.join(hex(b) for b in text.encode())
    assert decode_selection(tokens) == text


def test_decode_selection_passes_plain_strings_through():
    assert decode_selection('/tmp/a.dng') == '/tmp/a.dng'
    assert decode_selection('0xzz not bytes') == '0xzz not bytes'


def test_parse_uri_list_skips_comments_and_takes_first_entry():
    payload = '# comment\r\nfile:///tmp/my%20image.dng\r\nfile:///tmp/second.dng\r\n'
    assert parse_uri_list(payload) == '/tmp/my image.dng'


def test_parse_uri_list_handles_bare_path_and_empty_payload():
    assert parse_uri_list('/tmp/a.dng\n') == '/tmp/a.dng'
    assert parse_uri_list('') is None
    assert parse_uri_list('# only a comment\n') is None


def test_extract_image_planes_passes_through_two_dimensional_frames():
    data = np.zeros((4, 6), dtype=np.uint16)
    array, is_rgb = extract_image_planes(data)
    assert array.shape == (4, 6) and is_rgb is False


def test_extract_image_planes_moves_fits_plane_major_rgb_to_last_axis():
    data = np.stack([np.full((4, 6), v, dtype=np.uint16) for v in (10, 20, 30)])
    assert data.shape == (3, 4, 6)
    array, is_rgb = extract_image_planes(data)
    assert array.shape == (4, 6, 3) and is_rgb is True
    np.testing.assert_array_equal(array[0, 0], [10, 20, 30])


def test_extract_image_planes_keeps_channel_last_rgb_as_is():
    array, is_rgb = extract_image_planes(np.zeros((4, 6, 3), dtype=np.uint16))
    assert array.shape == (4, 6, 3) and is_rgb is True


def test_extract_image_planes_squeezes_degenerate_axes():
    array, is_rgb = extract_image_planes(np.zeros((1, 4, 6), dtype=np.uint16))
    assert array.shape == (4, 6) and is_rgb is False


def test_extract_image_planes_rejects_shapes_it_cannot_display():
    assert extract_image_planes(np.zeros((4, 6, 5), dtype=np.uint16)) is None
    assert extract_image_planes(np.zeros((2, 3, 4, 5), dtype=np.uint16)) is None
    assert extract_image_planes(np.array(7)) is None
    assert extract_image_planes(np.zeros(3, dtype=[('a', 'i4'), ('b', 'f8')])) is None


def test_overflow_folds_into_the_top_histogram_bin():
    data = np.array([4095, 5000, 60000, np.inf], dtype=np.float32)
    counts = compute_histogram_counts(data, 4095)
    assert int(counts[255]) == 3          # 4095 plus both over-range samples
    assert int(counts.sum()) == 3         # inf is dropped as non-finite


def test_overflow_saturates_display_instead_of_wrapping():
    data = np.array([[0, 4095], [40000, 65535]], dtype=np.float32)
    result = normalize_for_display(data, 4095)
    np.testing.assert_array_equal(result, np.array([[0, 255], [255, 255]], dtype=np.uint8))


def test_normalize_scales_each_range_to_full_brightness():
    for full_scale in (255, 1023, 4095, 16383, 65535):
        peak = normalize_for_display(np.array([[full_scale]], dtype=np.float32), full_scale)
        assert int(peak[0, 0]) == 255, full_scale
        assert int(normalize_for_display(np.array([[0]], dtype=np.float32), full_scale)[0, 0]) == 0


def test_normalized_float_data_uses_the_whole_range():
    data = np.array([[0.0, 0.5, 1.0]], dtype=np.float32)
    np.testing.assert_array_equal(normalize_for_display(data, 1.0), np.array([[0, 128, 255]], dtype=np.uint8))
    counts = compute_histogram_counts(data, 1.0)
    assert int(counts[0]) == 1 and int(counts[128]) == 1 and int(counts[255]) == 1


def test_detect_full_scale_picks_the_smallest_container_that_fits():
    assert detect_full_scale(np.array([0.0, 0.87])) == 1.0
    assert detect_full_scale(np.array([0, 4092])) == 4095.0
    assert detect_full_scale(np.array([0, 16383])) == 16383.0
    assert detect_full_scale(np.array([0, 65535])) == 65535.0
    assert detect_full_scale(np.array([np.nan, np.nan])) == 16383.0


def test_scale_span_counts_discrete_levels_for_integer_ranges():
    assert scale_span(16383) == 16384.0
    assert scale_span(255) == 256.0
    assert scale_span(1.0) == 1.0


def test_histogram_bin_ranges_follow_the_selected_scale():
    assert histogram_bin_ranges(4095)[0] == (0, 15)
    assert histogram_bin_ranges(4095)[255] == (4080, 4095)
    assert histogram_bin_ranges(65535)[255] == (65280, 65535)
    assert histogram_bin_ranges(255)[255] == (255, 255)
    low, high = histogram_bin_ranges(1.0)[255]
    assert round(low, 6) == 0.996094 and round(high, 6) == 1.0


def test_format_metadata_value_joins_sequences_and_caps_length():
    assert format_metadata_value((1, 2.5, "x")) == "1, 2.5, x"
    assert format_metadata_value("a" * 20, limit=8) == "aaaaaaa…"


def test_format_metadata_value_renders_binary_as_hex():
    assert format_metadata_value(b"ArcBlue\x00") == "ArcBlue"
    assert format_metadata_value(b"\x01\x01\x00\x00") == "01 01 00 00"


def test_tiff_tag_name_falls_back_to_the_dng_table():
    assert tiff_tag_name(271) == "Make"
    assert tiff_tag_name(33422) == "CFAPattern"
    assert tiff_tag_name(65000) == "Tag 65000"


def test_fits_header_rows_keeps_keyword_value_and_comment():
    header = fits.Header()
    header["EXPTIME"] = (120.0, "Exposure time in seconds")
    header["COMMENT"] = "written by a test"
    rows = fits_header_rows(header, "HDU 0")
    assert rows[0] == ("HDU 0", "EXPTIME", "120.0", "Exposure time in seconds")
    assert rows[1] == ("HDU 0", "COMMENT", "written by a test", "")


def test_shift_bayer_pattern_follows_the_crop_origin():
    assert shift_bayer_pattern("RGGB", 0, 0) == "RGGB"
    assert shift_bayer_pattern("RGGB", 0, 1) == "GRBG"
    assert shift_bayer_pattern("RGGB", 1, 0) == "GBRG"
    assert shift_bayer_pattern("RGGB", 3, 5) == "BGGR"  # only the parity matters


class FakeSizes:
    def __init__(self, top_margin, left_margin, height, width):
        self.top_margin, self.left_margin = top_margin, left_margin
        self.height, self.width = height, width


def test_resolve_active_area_prefers_a_tag_that_matches_the_decoded_frame():
    sizes = FakeSizes(0, 52, 5528, 8296)
    assert resolve_active_area((0, 52, 5528, 8348), (5528, 8352), sizes) == (0, 52, 5528, 8348)


def test_resolve_active_area_falls_back_to_libraw_margins():
    sizes = FakeSizes(4, 8, 100, 200)
    assert resolve_active_area(None, (108, 216), sizes) == (4, 8, 104, 208)
    # A tag sized differently from the decoded frame cannot be trusted.
    assert resolve_active_area((0, 0, 50, 50), (108, 216), sizes) == (4, 8, 104, 208)


def test_resolve_active_area_rejects_a_rectangle_outside_the_frame():
    assert resolve_active_area(None, (10, 10), FakeSizes(0, 0, 40, 40)) is None


def test_display_scale_fits_the_canvas_in_both_directions():
    assert display_scale((100, 200), (400, 400)) == 2.0  # width is the tighter fit
    assert display_scale((100, 200), (400, 400), zoom=1.5) == 3.0
    assert display_scale((4000, 2000), (400, 400)) == 0.1


def test_display_scale_without_enlarge_only_shrinks():
    assert display_scale((100, 200), (400, 400), enlarge=False) == 1.0
    assert display_scale((100, 200), (400, 400), zoom=2.0, enlarge=False) == 2.0  # zoom still applies
    assert display_scale((4000, 2000), (400, 400), enlarge=False) == 0.1


class FakeWheel:
    def __init__(self, **fields):
        self.__dict__.update(fields)


def test_wheel_direction_reads_x11_button_events():
    assert wheel_direction(FakeWheel(num=4)) == 1
    assert wheel_direction(FakeWheel(num=5)) == -1


def test_wheel_direction_reads_delta_on_windows_and_macos():
    assert wheel_direction(FakeWheel(num=0, delta=120)) == 1
    assert wheel_direction(FakeWheel(num=0, delta=-120)) == -1
    assert wheel_direction(FakeWheel(num=0, delta=0)) == 0


def test_next_zoom_steps_in_both_directions():
    assert next_zoom(1.0, 1, step=2.0) == 2.0
    assert next_zoom(1.0, -1, step=2.0) == 0.5


def test_next_zoom_stops_at_the_limits():
    assert next_zoom(1000.0, 1) == 32.0
    assert next_zoom(0.001, -1) == 0.05


def test_image_anchor_clamps_to_the_image():
    assert image_anchor(50, 200) == 0.25
    assert image_anchor(-10, 200) == 0.0
    assert image_anchor(500, 200) == 1.0
    assert image_anchor(50, 0) == 0.0


def test_anchor_scroll_fraction_keeps_the_point_under_the_cursor():
    # The point at 25% of a 400px image must land 40px into the viewport.
    assert anchor_scroll_fraction(0.25, 400, 40) == 0.15


def test_anchor_scroll_fraction_clamps_past_the_edges():
    assert anchor_scroll_fraction(0.0, 400, 40) == 0.0
    assert anchor_scroll_fraction(1.0, 400, 0) == 1.0
    assert anchor_scroll_fraction(0.5, 0, 10) == 0.0


def test_viewport_offset_clamps_the_window_inside_the_image():
    assert viewport_offset(120.7, 400, 1000) == 120
    assert viewport_offset(-30, 400, 1000) == 0
    assert viewport_offset(900, 400, 1000) == 600  # cannot scroll past the right edge
    assert viewport_offset(50, 400, 300) == 0  # image narrower than the window


def test_viewport_box_maps_the_visible_window_back_onto_the_source():
    # A 200x100 frame shown at 4x: the 400x200 window at (400, 200) covers its bottom-right quarter.
    assert viewport_box((400, 200), (400, 200), (800, 400), (200, 100)) == (100.0, 50.0, 200.0, 100.0)
    assert viewport_box((0, 0), (400, 200), (800, 400), (200, 100)) == (0.0, 0.0, 100.0, 50.0)


def test_viewport_box_clips_to_the_source_and_survives_an_empty_display():
    assert viewport_box((0, 0), (900, 500), (800, 400), (200, 100)) == (0.0, 0.0, 200.0, 100.0)
    assert viewport_box((0, 0), (10, 10), (0, 0), (200, 100)) == (0.0, 0.0, 200.0, 100.0)


def test_reduction_factor_keeps_the_prefiltered_frame_at_or_above_screen_size():
    assert reduction_factor(1.0) == 1  # native size and larger need no prefilter
    assert reduction_factor(4.0) == 1
    assert reduction_factor(0.6) == 1
    assert reduction_factor(0.5) == 2
    assert reduction_factor(0.2) == 4
    assert reduction_factor(0.01, limit=8) == 8  # the limit caps how far it shrinks
