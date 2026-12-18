<?php
// GET ?id=N: an accepted count as the mod saves it.
require __DIR__ . '/../lib.php';

$id = filter_input(INPUT_GET, 'id', FILTER_VALIDATE_INT, ['options' => ['min_range' => 1]]);
if (!$id) tc_fail(400, 'No count ID');
$query = tc_db()->prepare("SELECT data FROM counts WHERE id = ? AND status = 'accepted'");
$query->execute([$id]);
$data = $query->fetchColumn();
if ($data === false) tc_fail(404, 'This count is not in the database');
header('Content-Type: application/json; charset=utf-8');
header('Cache-Control: public, max-age=86400');
echo gzuncompress($data);
