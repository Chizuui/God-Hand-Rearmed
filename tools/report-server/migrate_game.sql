-- Once, on the live D1 made before the game column (npx wrangler d1 execute ghr-reports --remote --file migrate_game.sql).
ALTER TABLE reports ADD COLUMN game TEXT NOT NULL DEFAULT 'ghr';
