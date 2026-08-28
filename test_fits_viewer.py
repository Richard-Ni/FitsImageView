import numpy as np

from fits_viewer import compute_histogram_map, debayer_bayer, histogram_bin_ranges, normalize_for_display, parse_drop_filename, robust_range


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
