-- T7.11 (ADR 0036): whether somebody is a woman or a man, whom a part is written for, and the kinds of film people are at home in.

-- Follows from the first name; where that fits both, a dice of the career decides once. It changes nothing about fame, fees or skill.
ALTER TABLE person ADD COLUMN gender TEXT CHECK(gender IS NULL OR gender IN('female','male'));

-- NULL: anybody can play it. Only for parts in front of the camera.
ALTER TABLE project_role ADD COLUMN part_gender TEXT CHECK(part_gender IS NULL OR part_gender IN('female','male'));
ALTER TABLE story_character ADD COLUMN gender TEXT CHECK(gender IS NULL OR gender IN('female','male'));

-- What people are known to be good at. They bring one or two, and can learn more with their films. Everybody may know it.
CREATE TABLE person_speciality(
  person_id INTEGER NOT NULL REFERENCES person(id),
  genre_code TEXT NOT NULL REFERENCES genre(code),
  place INTEGER NOT NULL CHECK(place BETWEEN 1 AND 3), -- 1: known for this first
  since INTEGER NOT NULL,
  PRIMARY KEY(person_id,genre_code),
  UNIQUE(person_id,place)
) WITHOUT ROWID;
CREATE INDEX person_speciality_by_genre ON person_speciality(genre_code,person_id);
