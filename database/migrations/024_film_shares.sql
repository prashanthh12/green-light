-- T7.7 film shares (ADR 0032): famous directors and leads can work for a lower fee and a share of what the film earns in cinemas.

ALTER TABLE talent_offer ADD COLUMN share_bp INTEGER NOT NULL DEFAULT 0 CHECK(share_bp BETWEEN 0 AND 500);
ALTER TABLE talent_offer ADD COLUMN share_from TEXT NOT NULL DEFAULT 'costs' CHECK(share_from IN('costs','first_day'));
ALTER TABLE talent_offer ADD COLUMN round INTEGER NOT NULL DEFAULT 1 CHECK(round>=1);

-- What somebody asks for instead of an offer. The offer stays open until the studio answers.
CREATE TABLE offer_counter(
  offer_id INTEGER NOT NULL REFERENCES talent_offer(id),
  round INTEGER NOT NULL CHECK(round>=1),
  fee_minor INTEGER NOT NULL CHECK(fee_minor>0),
  share_bp INTEGER NOT NULL CHECK(share_bp BETWEEN 0 AND 500),
  share_from TEXT NOT NULL CHECK(share_from IN('costs','first_day')),
  offered_fee_minor INTEGER NOT NULL CHECK(offered_fee_minor>0), -- what this is the answer to
  offered_share_bp INTEGER NOT NULL CHECK(offered_share_bp BETWEEN 0 AND 500),
  offered_from TEXT NOT NULL CHECK(offered_from IN('costs','first_day')),
  takes_offer INTEGER NOT NULL CHECK(takes_offer IN(0,1)), -- signs for that offer when the studio says no
  made_at INTEGER NOT NULL,
  valid_until INTEGER NOT NULL CHECK(valid_until>made_at),
  answer TEXT CHECK(answer IN('accepted','refused','new_terms','lapsed','withdrawn')),
  answered_at INTEGER,
  PRIMARY KEY(offer_id,round),
  CHECK((answer IS NULL)=(answered_at IS NULL))
) WITHOUT ROWID;
CREATE UNIQUE INDEX offer_counter_waiting ON offer_counter(offer_id) WHERE answer IS NULL;

-- An offer that ends in another way ends the talks.
CREATE TRIGGER offer_counter_ends AFTER UPDATE OF status ON talent_offer WHEN NEW.status<>'pending'
BEGIN
  UPDATE offer_counter SET answer='withdrawn',answered_at=COALESCE(NEW.responded_at,made_at) WHERE offer_id=NEW.id AND answer IS NULL;
END;

CREATE TABLE film_share(
  contract_id INTEGER PRIMARY KEY REFERENCES talent_contract(id),
  project_id INTEGER NOT NULL REFERENCES project(id),
  person_id INTEGER NOT NULL REFERENCES person(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  share_bp INTEGER NOT NULL CHECK(share_bp BETWEEN 1 AND 500),
  share_from TEXT NOT NULL CHECK(share_from IN('costs','first_day')),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  earned_minor INTEGER NOT NULL DEFAULT 0 CHECK(earned_minor>=0),
  paid_minor INTEGER NOT NULL DEFAULT 0 CHECK(paid_minor BETWEEN 0 AND earned_minor),
  first_paid_at INTEGER,
  CHECK((paid_minor=0)=(first_paid_at IS NULL))
);
CREATE INDEX film_share_by_project ON film_share(project_id);
CREATE INDEX film_share_owed ON film_share(project_id) WHERE earned_minor>paid_minor;

CREATE TRIGGER film_share_limit BEFORE INSERT ON film_share
WHEN NEW.share_bp+(SELECT COALESCE(sum(s.share_bp),0) FROM film_share s JOIN talent_contract k ON k.id=s.contract_id WHERE s.project_id=NEW.project_id AND k.status<>'terminated')>500
BEGIN
  SELECT RAISE(ABORT,'a film gives away 5% at most');
END;
CREATE TRIGGER film_share_terms BEFORE UPDATE ON film_share
WHEN NEW.contract_id<>OLD.contract_id OR NEW.project_id<>OLD.project_id OR NEW.person_id<>OLD.person_id OR NEW.company_id<>OLD.company_id
  OR NEW.share_bp<>OLD.share_bp OR NEW.share_from<>OLD.share_from OR NEW.currency_code<>OLD.currency_code
  OR NEW.earned_minor<OLD.earned_minor OR NEW.paid_minor<OLD.paid_minor
BEGIN
  SELECT RAISE(ABORT,'the terms of a share stay, and nothing is taken back');
END;
