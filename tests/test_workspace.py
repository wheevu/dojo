"""Contract checks against the real Qt HTTP server, never real practice records."""

import json
import os
from datetime import date, timedelta
from pathlib import Path
import time
import unittest
import urllib.error
import urllib.request

from support.workspace_fixture import Workspace


def crafted_attempt(attempt_id, **overrides):
    """A minimal valid RingAttempt JSON body for seeded-storage tests."""
    data = {
        'id': attempt_id,
        'bankId': 'D01',
        'bank': 'Diagnostic',
        'title': 'One value, three names',
        'prompt': 'Predict the output of a short program.',
        'passCondition': 'Predict all output.',
        'mode': 'practice',
        'rowMode': 'explain',
        'startedAt': '2026-10-18T15:04:47',
        'durationSeconds': 720,
        'remainingSeconds': 700,
        'elapsedSeconds': 20,
        'answer': 'seeded answer',
        'paused': True,
        'exercise': {'id': 'D01', 'answerKind': 'explain', 'checklist': ['one thing']},
    }
    data.update(overrides)
    return data


def review_log_block(bank_id, entry_date, next_review, attempt_id='seed-1'):
    return (
        f'\n## {entry_date} - {bank_id}\n\n'
        '- Stage: 0. Diagnostic\n'
        '- Rung: n/a\n'
        '- Mode: explain\n'
        '- Attempt: independent\n'
        '- Result: partial\n'
        '- Hints: none\n'
        f'- Evidence: outcome partial; explicit self-review; no notes recorded; attempt-id={attempt_id}\n'
        '- Status: new -> drilling\n'
        f'- Next review: {next_review}\n'
        f'<!-- dojo-attempt:{attempt_id} -->\n'
    )


def review_log_pass(bank_id, entry_date, attempt_id):
    return (
        f'\n## {entry_date} - {bank_id}\n\n'
        '- Stage: 0. Diagnostic\n'
        '- Rung: C01.1\n'
        '- Mode: explain\n'
        '- Attempt: independent\n'
        '- Result: pass\n'
        '- Hints: none\n'
        f'- Evidence: outcome pass; Output matches.; no notes recorded; attempt-id={attempt_id}\n'
        '- Status: drilling -> drilling\n'
        '- Next review: 2026-10-25\n'
        f'<!-- dojo-attempt:{attempt_id} -->\n'
    )


class FocusedWorkspaceTests(unittest.TestCase):
    def setUp(self):
        self.app = Workspace()
        self.addCleanup(self.app.close)
        self.app.start()

    def start(self, bank='D01', mode='practice'):
        result = self.app.request('/api/ring/start', {'bankId': bank, 'mode': mode, 'durationSeconds': 720})
        self.assertTrue(result['ok'], result)
        return result['attempt']

    def test_complete_exercise_and_verified_record_without_model(self):
        attempt = self.start()
        exercise = attempt['exercise']
        self.assertTrue(exercise['code'])
        self.assertNotIn('expectedOutput', exercise)
        self.assertNotIn('explanation', exercise)
        answer = self.app.exercises['D01']['expectedOutput']
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': answer}))
        self.assertTrue(checked['ok'], checked)
        self.assertEqual(checked['feedback']['kind'], 'correct')
        self.assertTrue(checked['feedback']['verified'])
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        self.assertIn('Attempt: independent', closed['reviewLogEntry'])
        files = list((self.app.root / 'Review sessions').glob('session*.json'))
        self.assertEqual(len(files), 1)
        record = json.loads(files[0].read_text())
        self.assertEqual(record['questions'][0]['result'], 'solved clean')
        self.assertFalse(self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})['ok'])
        self.assertEqual((self.app.root / 'practice/review-log.md').read_text().count('\n## '), 1)

    def test_pause_restores_drafts_and_timer_without_recording_failure(self):
        attempt = self.start()
        saved = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'my draft', 'notes': 'try references', 'coachDraft': 'Explain this line', 'paused': True})
        self.assertTrue(saved['ok'], saved)
        remaining = saved['attempt']['remainingSeconds']
        self.app.stop()
        self.app.start()
        restored = self.app.request('/api/ring/status')['attempt']
        self.assertEqual(restored['id'], attempt['id'])
        self.assertEqual(restored['answer'], 'my draft')
        self.assertEqual(restored['coachDraft'], 'Explain this line')
        self.assertTrue(restored['paused'])
        self.assertLessEqual(abs(restored['remainingSeconds'] - remaining), 1)
        self.assertEqual(list((self.app.root / 'Review sessions').glob('session*.json')), [])
        resume = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'paused': False})
        self.assertFalse(resume['attempt']['paused'])

    def test_incorrect_or_edited_answer_cannot_be_saved_as_verified_pass(self):
        attempt = self.start()
        result = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'definitely wrong'}))
        self.assertEqual(result['feedback']['kind'], 'incorrect')
        self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'edited but not checked'})
        self.assertFalse(self.app.request('/api/ring/status')['attempt'].get('feedback'))
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        if closed['ok']:
            self.assertNotEqual(closed['summary']['outcome'], 'pass')
        else:
            self.assertTrue(closed.get('error'))

    def test_correction_after_revealed_wrong_answer_is_guided(self):
        attempt = self.start()
        self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'wrong'}))
        self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']}))
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        self.assertIn('Attempt: guided', closed['reviewLogEntry'])

    def test_self_review_is_labelled_not_machine_verified(self):
        attempt = self.start('D03')
        checked = self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'Buffer bytes until a newline. Handle EOF and EAGAIN separately.'})
        self.assertTrue(checked['ok'], checked)
        feedback = checked['feedback']
        self.assertEqual(feedback['kind'], 'self-review')
        self.assertFalse(feedback['verified'])
        self.assertGreater(len(feedback['checklist']), 1)

    def test_real_judge_checks_code_from_the_answer_field(self):
        attempt = self.start('D04')
        correct = (self.app.root / 'judge/problems/two-sum/solutions/correct.cpp').read_text()
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': correct}))
        self.assertTrue(checked['ok'], checked)
        self.assertEqual(checked['feedback']['kind'], 'correct', checked)
        self.assertTrue(checked['feedback']['verified'])

    def test_real_judge_accepts_a_whole_program_fixture(self):
        attempt = self.start('C03')
        reference = (self.app.root / 'practice/exercises/C03/reference.cpp').read_text()
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': reference}))
        self.assertTrue(checked['ok'], checked)
        self.assertEqual(checked['feedback']['kind'], 'correct', checked)
        self.assertTrue(checked['feedback']['verified'])

    def test_real_judge_keeps_raw_crlf_fixture_input(self):
        attempt = self.start('P04')
        starter = attempt['exercise']['starter']
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': starter}))
        self.assertTrue(checked['ok'], checked)
        self.assertEqual(checked['feedback']['kind'], 'incorrect', checked)

    def check_code(self, answer, timeout=40):
        attempt = self.start('D04')
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': answer}),
                                      timeout=timeout)
        self.assertTrue(checked['ok'], checked)
        return attempt, checked['feedback']

    def test_code_check_classifies_compile_errors(self):
        _, feedback = self.check_code('class Solution { public: std::vector<int> twoSum(')
        self.assertEqual(feedback['kind'], 'incorrect')
        self.assertEqual(feedback['failureKind'], 'compile')
        self.assertEqual(feedback['failedTest'], '')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 0)
        self.assertTrue(feedback['verified'])
        self.assertEqual(feedback['results'], [])

    def test_code_check_wrong_output_carries_the_first_mismatch(self):
        wrong = (self.app.root / 'judge/problems/two-sum/solutions/wrong.cpp').read_text()
        _, feedback = self.check_code(wrong)
        self.assertEqual(feedback['failureKind'], 'wrong-output')
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)
        mismatch = feedback['mismatch']
        self.assertEqual(mismatch['line'], 1)
        self.assertEqual(mismatch['expectedLine'], '0 1')
        self.assertEqual(mismatch['actualLine'], '0 2')
        self.assertTrue(mismatch['expectedPresent'])
        self.assertTrue(mismatch['actualPresent'])
        self.assertEqual([row['test'] for row in feedback['results']], ['001', '002', '003'])
        self.assertTrue(all(row['reason'] == 'mismatch' for row in feedback['results']))

    def test_code_check_runtime_failure_carries_the_exit_code(self):
        source = '''#include <cstdlib>
#include <vector>
class Solution {
public:
    std::vector<int> twoSum(std::vector<int>& nums, int target) { std::exit(2); }
};
'''
        _, feedback = self.check_code(source)
        self.assertEqual(feedback['failureKind'], 'runtime')
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)
        self.assertEqual(feedback['exitCode'], 2)

    def test_code_check_sanitizer_report_is_a_failed_case(self):
        source = '''#include <vector>
class Solution {
public:
    std::vector<int> twoSum(std::vector<int>& nums, int target) {
        int *heap = new int[2];
        heap[0] = 0;
        heap[1] = 1;
        heap[7] = target + static_cast<int>(nums.size());
        std::vector<int> answer{heap[0], heap[1]};
        delete[] heap;
        return answer;
    }
};
'''
        _, feedback = self.check_code(source)
        self.assertEqual(feedback['failureKind'], 'sanitizer')
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)
        self.assertTrue(feedback['diagnostics'])

    def test_code_check_output_limit_stays_a_failed_case(self):
        source = '''#include <cstdio>
#include <vector>
class Solution {
public:
    std::vector<int> twoSum(std::vector<int>&, int) {
        for (int index = 0; index < 80000; ++index) std::putchar('x');
        std::fflush(stdout);
        return {0, 1};
    }
};
'''
        _, feedback = self.check_code(source)
        self.assertEqual(feedback['failureKind'], 'output-limit')
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)
        self.assertTrue(feedback['verified'])

    def test_code_check_timeout_reports_the_configured_limit(self):
        hang = (self.app.root / 'judge/problems/two-sum/solutions/infinite.cpp').read_text()
        _, feedback = self.check_code(hang, timeout=90)
        self.assertEqual(feedback['failureKind'], 'timeout')
        self.assertEqual(feedback['timeoutMs'], 5000)
        self.assertEqual(feedback['failedTest'], '001')
        self.assertEqual(feedback['passedCount'], 0)
        self.assertEqual(feedback['totalCount'], 3)

    def test_check_that_cannot_start_refuses_a_saved_outcome(self):
        self.app.stop()
        self.app.judge_bin = self.app.root / 'judge-missing' / 'judge'
        self.app.start()
        attempt = self.start('D04')
        checked = self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'class Solution {};'})
        self.assertTrue(checked['ok'], checked)
        feedback = checked['feedback']
        self.assertEqual(feedback['kind'], 'error')
        self.assertEqual(feedback['failureKind'], 'infra')
        self.assertFalse(feedback['verified'])
        refusal = 'That check did not run. Check again, or save and leave without recording a result.'
        refused = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'fail'})
        self.assertFalse(refused['ok'], refused)
        self.assertEqual(refused['error'], refusal)
        self.assertEqual(list((self.app.root / 'Review sessions').glob('session*.json')), [])
        self.assertEqual((self.app.root / 'practice/review-log.md').read_text().count('\n## '), 0)
        # Save and leave stays available, and the refusal survives a restart.
        self.assertTrue(self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'paused': True})['ok'])
        self.app.stop()
        del self.app.judge_bin
        self.app.start()
        still_refused = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'fail'})
        self.assertFalse(still_refused['ok'], still_refused)
        self.assertEqual(still_refused['error'], refusal)
        # A later check that really runs restores normal recording.
        correct = (self.app.root / 'judge/problems/two-sum/solutions/correct.cpp').read_text()
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': correct}))
        self.assertEqual(checked['feedback']['kind'], 'correct', checked)
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        self.assertEqual(len(list((self.app.root / 'Review sessions').glob('session*.json'))), 1)

    def test_mock_mode_cannot_be_bypassed_by_client_claimed_learn(self):
        attempt = self.start(mode='mock')
        for declared in ['learn', 'practice', 'mock']:
            result = self.app.request('/api/assistant/ask', {'mode': declared, 'text': 'Please explain'})
            self.assertFalse(result['ok'], result)
        result = self.app.finish_job(self.app.request('/api/ring/help', {'attemptId': attempt['id'], 'kind': 'hint'}))
        self.assertTrue(result['ok'], result)
        state = self.app.request('/api/ring/status')['attempt']
        self.assertTrue(state['assisted'])
        self.assertGreater(state['hintCount'], 0)

    def test_explicit_mock_attempt_cannot_be_bypassed_by_claimed_practice(self):
        attempt = self.start(mode='mock')
        result = self.app.request('/api/assistant/ask', {
            'attemptId': attempt['id'], 'mode': 'practice', 'text': 'explain this'
        })
        self.assertFalse(result['ok'], result)

    def test_explicit_assistant_attempt_stays_attributed_when_another_is_focused(self):
        first = self.start('D01')
        second = self.start('D02')
        started = self.app.request('/api/assistant/ask', {
            'attemptId': first['id'], 'mode': 'practice', 'text': '__slow__ explain this'
        })
        self.assertTrue(started['ok'], started)
        self.assertEqual(started['attemptId'], first['id'])
        self.app.request('/api/ring/save', {'attemptId': second['id'], 'answer': 'other draft'})
        result = self.app.finish_job(started)
        self.assertEqual(result['attemptId'], first['id'])
        self.assertEqual(result['attempt']['id'], first['id'])
        status = {row['id']: row for row in self.app.request('/api/ring/status')['attempts']}
        self.assertEqual(status[first['id']]['answer'], '')
        self.assertEqual(status[second['id']]['answer'], 'other draft')
        self.assertTrue(any(row['kind'] == 'coach-reply' for row in status[first['id']]['helpHistory']))
        self.assertFalse(any(row['kind'] == 'coach-reply' for row in status[second['id']]['helpHistory']))

    def test_explicit_unknown_assistant_attempt_does_not_fall_back_to_focus(self):
        attempt = self.start()
        result = self.app.request('/api/assistant/ask', {
            'attemptId': 'unknown', 'mode': 'practice', 'text': 'help'
        })
        self.assertFalse(result['ok'], result)
        self.assertEqual(self.app.request('/api/ring/status')['attempt']['id'], attempt['id'])

    def test_coach_is_nonblocking_cancellable_and_preserves_saved_draft(self):
        attempt = self.start()
        started = time.monotonic()
        result = self.app.request('/api/assistant/ask', {'text': '__slow__ explanation', 'mode': 'practice'})
        self.assertTrue(result['ok'], result)
        self.assertEqual(result['state'], 'running')
        self.assertLess(time.monotonic() - started, 1.5)
        saved = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'saved during response', 'paused': True})
        self.assertTrue(saved['ok'], saved)
        cancelled = self.app.request('/api/assistant/cancel', {'jobId': result['jobId']})
        self.assertTrue(cancelled['ok'], cancelled)
        status = self.app.request('/api/ring/status')['attempt']
        self.assertEqual(status['answer'], 'saved during response')
        self.assertTrue(status['paused'])
        self.assertTrue(status['assisted'])

    def test_second_start_keeps_the_first_attempt_open(self):
        first = self.start()
        self.app.request('/api/ring/save', {'attemptId': first['id'], 'answer': 'keep me'})
        second = self.app.request('/api/ring/start', {'bankId': 'D02', 'mode': 'practice'})
        self.assertTrue(second['ok'], second)
        self.assertEqual(second['pausedAttemptIds'], [first['id']])
        status = self.app.request('/api/ring/status')
        by_id = {item['id']: item for item in status['attempts']}
        self.assertEqual(sorted(by_id), sorted([first['id'], second['attempt']['id']]))
        self.assertEqual(by_id[first['id']]['answer'], 'keep me')
        self.assertFalse(by_id[first['id']]['running'])
        self.assertTrue(by_id[second['attempt']['id']]['running'])
        self.assertEqual(status['attempt']['id'], second['attempt']['id'])

    def test_repeated_start_of_the_same_row_reuses_the_open_attempt(self):
        first = self.start()
        again = self.app.request('/api/ring/start', {'bankId': 'D01', 'mode': 'practice'})
        self.assertTrue(again['ok'], again)
        self.assertTrue(again.get('reused'), again)
        self.assertEqual(again['attempt']['id'], first['id'])
        self.assertEqual(len(self.app.request('/api/ring/status')['attempts']), 1)

    def test_start_rotates_to_an_unseen_variant_and_logs_it(self):
        first = self.start()
        self.assertEqual(first['exercise']['id'], 'D01')
        self.assertEqual(first['exercise']['variantIndex'], 1)
        self.assertEqual(first['exercise']['variantCount'], 5)
        self.app.request('/api/ring/check', {
            'attemptId': first['id'],
            'answer': self.app.exercises['D01']['expectedOutput'],
        })
        closed = self.app.request('/api/ring/close', {'attemptId': first['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        self.assertIn('- Exercise: D01\n', closed['reviewLogEntry'])

        second = self.start()
        self.assertEqual(second['exercise']['id'], 'D01-2')
        self.assertEqual(second['exercise']['variantIndex'], 2)
        self.assertEqual(second['exercise']['variantCount'], 5)

    def test_fresh_start_keeps_the_open_draft_and_picks_another_variant(self):
        first = self.start()
        self.app.request('/api/ring/save', {'attemptId': first['id'], 'answer': 'keep me'})
        fresh = self.app.request('/api/ring/start', {'bankId': 'D01', 'mode': 'practice', 'fresh': True})
        self.assertTrue(fresh['ok'], fresh)
        self.assertFalse(fresh['reused'])
        self.assertEqual(fresh['attempt']['exercise']['id'], 'D01-2')
        self.assertIn(first['id'], fresh['pausedAttemptIds'])
        status = self.app.request('/api/ring/status')
        by_id = {item['id']: item for item in status['attempts']}
        self.assertEqual(by_id[first['id']]['answer'], 'keep me')

    def test_named_variant_starts_that_exact_exercise(self):
        started = self.app.request('/api/ring/start', {
            'bankId': 'D01', 'mode': 'practice', 'exerciseId': 'D01-3',
        })
        self.assertTrue(started['ok'], started)
        self.assertEqual(started['attempt']['exercise']['id'], 'D01-3')
        self.assertEqual(started['attempt']['exercise']['variantIndex'], 3)

    def test_named_variant_must_belong_to_the_row(self):
        refused = self.app.request('/api/ring/start', {
            'bankId': 'D01', 'mode': 'practice', 'exerciseId': 'D02',
        })
        self.assertFalse(refused['ok'], refused)
        self.assertIn('not part of this row', refused['error'])

    def test_old_log_entries_count_as_the_first_variant(self):
        log = self.app.root / 'practice/review-log.md'
        log.write_text('# Review log\n\n' + review_log_block('D01', '2026-10-18', '2026-10-21'))
        attempt = self.start()
        self.assertEqual(attempt['exercise']['id'], 'D01-2')

    def test_library_and_queue_report_the_variant_pool(self):
        bootstrap = self.app.request('/api/bootstrap')
        row = next(item for item in bootstrap['library']['banks'] if item['id'] == 'D01')
        self.assertEqual(row['variantCount'], 5)
        self.assertEqual(row['title'], 'One object, several names')
        top = bootstrap['queue']['top']
        self.assertEqual(top['id'], 'D01')
        self.assertEqual(top['variantCount'], 5)
        self.assertEqual(top['title'], 'One object, several names')

    def test_core_module_starts_with_its_variant_pool(self):
        started = self.app.request('/api/ring/start', {'bankId': 'C02', 'mode': 'practice'})
        self.assertTrue(started['ok'], started)
        self.assertEqual(started['attempt']['exercise']['id'], 'C02')
        self.assertEqual(started['attempt']['exercise']['variantCount'], 5)
        row = next(item for item in self.app.request('/api/bootstrap')['library']['banks'] if item['id'] == 'C02')
        self.assertEqual(row['variantCount'], 5)
        self.assertEqual(row['title'], 'Pointers, const, and temporaries')

    def test_a_row_reaches_solid_without_a_second_mode(self):
        today = date.today()
        log = self.app.root / 'practice/review-log.md'
        log.write_text(
            '# Review log\n\n'
            + review_log_pass('D01', (today - timedelta(days=10)).isoformat(), 'older-1')
            + review_log_pass('D01', (today - timedelta(days=3)).isoformat(), 'older-2')
        )
        attempt = self.start()
        variant = attempt['exercise']['id']
        self.app.request('/api/ring/check', {
            'attemptId': attempt['id'],
            'answer': self.app.exercises[variant]['expectedOutput'],
        })
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        self.assertEqual(closed['summary']['status'], 'drilling -> solid')
        self.assertEqual(closed['summary']['nextReview'], '30-day maintenance')

    def test_only_one_clock_runs_and_both_attempts_survive_a_restart(self):
        first = self.start()
        self.app.request('/api/ring/save', {'attemptId': first['id'], 'answer': 'kept across restart'})
        time.sleep(1.2)
        second = self.app.request('/api/ring/start', {'bankId': 'D02', 'mode': 'practice'})['attempt']
        time.sleep(1.2)
        status = self.app.request('/api/ring/status')
        by_id = {item['id']: item for item in status['attempts']}
        self.assertLessEqual(by_id[first['id']]['elapsedSeconds'], 2, by_id[first['id']])
        self.assertGreaterEqual(by_id[second['id']]['elapsedSeconds'], 1, by_id[second['id']])
        self.assertFalse(by_id[first['id']]['running'])
        self.app.stop()
        self.app.start()
        restored = {item['id']: item for item in self.app.request('/api/ring/status')['attempts']}
        self.assertEqual(restored[first['id']]['answer'], 'kept across restart')
        self.assertIn(second['id'], restored)

    def test_discard_removes_the_attempt_and_writes_no_record(self):
        attempt = self.start()
        before_log = self.app.root.joinpath('practice/review-log.md').read_text()
        result = self.app.request('/api/ring/discard', {'attemptId': attempt['id']})
        self.assertTrue(result['ok'], result)
        self.assertEqual(result['discardedId'], attempt['id'])
        self.assertEqual(self.app.request('/api/ring/status')['attempts'], [])
        self.assertEqual(list((self.app.root / 'Review sessions').glob('session*.json')), [])
        self.assertEqual(self.app.root.joinpath('practice/review-log.md').read_text(), before_log)
        missing = self.app.request('/api/ring/discard', {'attemptId': 'nope'})
        self.assertFalse(missing['ok'], missing)

    def test_discarding_an_attempt_cancels_its_running_job(self):
        attempt = self.start()
        asked = self.app.request('/api/assistant/ask', {
            'text': '__slow__ explanation', 'mode': 'practice', 'attemptId': attempt['id']
        })
        self.assertTrue(asked['ok'], asked)
        self.assertEqual(self.app.request('/api/assistant/job')['state'], 'running')
        discarded = self.app.request('/api/ring/discard', {'attemptId': attempt['id']})
        self.assertTrue(discarded['ok'], discarded)
        job = self.app.request('/api/assistant/job')
        self.assertEqual(job['state'], 'cancelled')
        self.assertEqual(job['attemptId'], attempt['id'])

    def test_failed_discard_keeps_the_live_attempt_and_its_draft(self):
        attempt = self.start()
        self.app.request('/api/ring/help', {'attemptId': attempt['id'], 'kind': 'hint'})
        self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'draft', 'notes': 'keep notes'})
        store = self.app.root / 'Review sessions/.attempts.json'
        store.unlink()
        store.mkdir()
        failed = self.app.request('/api/ring/discard', {'attemptId': attempt['id']})
        self.assertFalse(failed['ok'], failed)
        self.assertTrue(store.is_dir())
        store.rmdir()
        self.assertTrue(self.app.request('/api/ring/status')['attempts'])
        state = self.app.request('/api/ring/status')['attempt']
        self.assertEqual(state['answer'], 'draft')
        self.assertEqual(state['notes'], 'keep notes')
        self.assertTrue(state['assisted'])
        self.assertTrue(state['running'])
        self.app.stop()
        self.app.start()
        restored = self.app.request('/api/ring/status')['attempt']
        self.assertEqual(restored['answer'], 'draft')
        self.assertEqual(restored['notes'], 'keep notes')

    def test_failed_start_preserves_the_existing_running_attempt(self):
        first = self.start()
        self.app.request('/api/ring/save', {'attemptId': first['id'], 'answer': 'original'})
        store = self.app.root / 'Review sessions/.attempts.json'
        store.unlink()
        store.mkdir()
        failed = self.app.request('/api/ring/start', {'bankId': 'D02', 'mode': 'practice'})
        self.assertFalse(failed['ok'], failed)
        store.rmdir()
        status = self.app.request('/api/ring/status')
        self.assertEqual(len(status['attempts']), 1)
        self.assertEqual(status['attempt']['id'], first['id'])
        self.assertTrue(status['attempt']['running'])
        self.assertEqual(status['attempt']['answer'], 'original')

    def test_failed_save_does_not_replace_the_live_draft(self):
        attempt = self.start()
        self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'original'})
        store = self.app.root / 'Review sessions/.attempts.json'
        store.unlink()
        store.mkdir()
        failed = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'must not stick'})
        self.assertFalse(failed['ok'], failed)
        store.rmdir()
        state = self.app.request('/api/ring/status')['attempt']
        self.assertEqual(state['answer'], 'original')
        self.assertTrue(state['running'])

    def test_discard_refuses_an_attempt_whose_result_is_still_saving(self):
        closing = crafted_attempt('closing-1')
        closing['closingOutcome'] = 'pass'
        workspace = Workspace(seed_attempts={'attempts': [closing]})
        self.addCleanup(workspace.close)
        workspace.start()
        refused = workspace.request('/api/ring/discard', {'attemptId': 'closing-1'})
        self.assertFalse(refused['ok'], refused)
        self.assertIn('Finish saving', refused['error'])

    def test_migration_imports_the_legacy_attempt_once(self):
        legacy_path = None
        workspace = Workspace(seed_attempts={'legacy': crafted_attempt('legacy-1', answer='from the old file')})
        self.addCleanup(workspace.close)
        legacy_path = workspace.root / 'Review sessions/.active-attempt.json'
        legacy_bytes = legacy_path.read_bytes()
        workspace.start()
        status = workspace.request('/api/ring/status')
        self.assertEqual(status['attempt']['id'], 'legacy-1', status)
        self.assertTrue((workspace.root / 'Review sessions/.attempts.json').exists())
        self.assertEqual(legacy_path.read_bytes(), legacy_bytes)
        workspace.stop()
        workspace.start()
        self.assertEqual(workspace.request('/api/ring/status')['attempt']['answer'], 'from the old file')
        self.assertEqual(legacy_path.read_bytes(), legacy_bytes)

    def test_malformed_attempt_storage_refuses_new_work(self):
        workspace = Workspace(seed_attempts='malformed')
        self.addCleanup(workspace.close)
        workspace.start()
        status = workspace.request('/api/ring/status')
        self.assertFalse(status['ok'], status)
        self.assertTrue(status['error'])
        refused = workspace.request('/api/ring/start', {'bankId': 'D01', 'mode': 'practice'})
        self.assertFalse(refused['ok'], refused)

    def test_corrupt_storage_is_preserved_byte_for_byte_on_shutdown(self):
        workspace = Workspace(seed_attempts='malformed')
        self.addCleanup(workspace.close)
        path = workspace.root / 'Review sessions/.attempts.json'
        original = path.read_bytes()
        workspace.start()
        workspace.stop()
        self.assertEqual(path.read_bytes(), original)

    def test_structurally_invalid_attempt_storage_fails_closed(self):
        invalid_sets = [
            [crafted_attempt('a'), crafted_attempt('a')],
            [crafted_attempt('a', hintCount='2')],
        ]
        for attempts in invalid_sets:
            with self.subTest(attempts=attempts):
                workspace = Workspace(seed_attempts={'attempts': attempts})
                try:
                    path = workspace.root / 'Review sessions/.attempts.json'
                    original = path.read_bytes()
                    workspace.start()
                    self.assertFalse(workspace.request('/api/ring/status')['ok'])
                    workspace.stop()
                    self.assertEqual(path.read_bytes(), original)
                finally:
                    workspace.close()

    def test_wrongly_typed_attempt_storage_is_refused_and_preserved(self):
        invalid_fields = [
            ('answer', 42),
            ('notes', ['note']),
            ('coachDraft', 7),
            ('feedback', 'correct'),
            ('hints', 'one hint'),
            ('helpHistory', ['plain text']),
            ('exercise', 'D01'),
            ('closingSummary', []),
            ('closingSession', 'session1'),
            ('answerRevealed', 'yes'),
            ('checklistShown', 'false'),
            ('paused', 'true'),
            ('closedOutcome', 'passed'),
            ('closingOutcome', 'unknown'),
        ]
        for field, value in invalid_fields:
            with self.subTest(field=field):
                workspace = Workspace(seed_attempts={'attempts': [crafted_attempt('bad', **{field: value})]})
                try:
                    path = workspace.root / 'Review sessions/.attempts.json'
                    original = path.read_bytes()
                    workspace.start()
                    status = workspace.request('/api/ring/status')
                    self.assertFalse(status['ok'], status)
                    self.assertIn(field, status['error'])
                    refused = workspace.request('/api/ring/start', {'bankId': 'D01', 'mode': 'practice'})
                    self.assertFalse(refused['ok'], refused)
                    workspace.stop()
                    self.assertEqual(path.read_bytes(), original)
                finally:
                    workspace.close()

    def test_wrongly_typed_legacy_storage_is_refused_without_migrating(self):
        invalid_fields = [('answer', 42), ('hints', [1]), ('closedOutcome', 'great')]
        for field, value in invalid_fields:
            with self.subTest(field=field):
                legacy = crafted_attempt('legacy-bad', **{field: value})
                workspace = Workspace(seed_attempts={'legacy': legacy})
                try:
                    legacy_path = workspace.root / 'Review sessions/.active-attempt.json'
                    original = legacy_path.read_bytes()
                    workspace.start()
                    status = workspace.request('/api/ring/status')
                    self.assertFalse(status['ok'], status)
                    self.assertIn(field, status['error'])
                    refused = workspace.request('/api/ring/start', {'bankId': 'D01', 'mode': 'practice'})
                    self.assertFalse(refused['ok'], refused)
                    workspace.stop()
                    self.assertEqual(legacy_path.read_bytes(), original)
                    self.assertFalse((workspace.root / 'Review sessions/.attempts.json').exists())
                finally:
                    workspace.close()

    def test_a_fully_typed_attempt_storage_still_loads(self):
        hints = ['hint at 2026-10-18T15:10:00']
        help_history = [{'kind': 'hint-reply', 'text': 'try the stack'}]
        attempt = crafted_attempt(
            'full-1',
            difficulty='easy',
            rung='C01.1',
            updatedAt='2026-10-19T11:00:00.000',
            hintCount=1,
            answerRevealed=True,
            assisted=True,
            hints=hints,
            notes='draft note',
            sessionWritten=False,
            logWritten=False,
            sessionFile='',
            answer='a draft answer',
            coachDraft='coach draft',
            helpHistory=help_history,
            paused=True,
            elapsedMillisecondsRemainder=250,
            feedback={'kind': 'partial', 'verified': True},
            checklistShown=True,
            closedOutcome='',
            closingOutcome='',
            closingLog='',
            closingSummary={},
            closingSession={},
        )
        workspace = Workspace(seed_attempts={'attempts': [attempt]})
        self.addCleanup(workspace.close)
        workspace.start()
        status = workspace.request('/api/ring/status')
        self.assertTrue(status['ok'], status)
        state = status['attempt']
        self.assertEqual(state['id'], 'full-1')
        self.assertEqual(state['answer'], 'a draft answer')
        self.assertEqual(state['notes'], 'draft note')
        self.assertEqual(state['coachDraft'], 'coach draft')
        self.assertEqual(state['hintCount'], 1)
        self.assertTrue(state['answerRevealed'])
        self.assertTrue(state['assisted'])
        self.assertEqual(state['helpHistory'], help_history)
        workspace.stop()
        saved = json.loads((workspace.root / 'Review sessions/.attempts.json').read_text())
        self.assertEqual(saved['version'], 1)
        self.assertEqual(saved['attempts'][0]['hints'], hints)
        self.assertEqual(saved['attempts'][0]['helpHistory'], help_history)

    def test_a_valid_closed_outcome_stays_filtered_and_storage_is_preserved(self):
        closed = crafted_attempt('closed-1', closedOutcome='pass', closingOutcome='pass')
        workspace = Workspace(seed_attempts={'attempts': [closed]})
        try:
            path = workspace.root / 'Review sessions/.attempts.json'
            original = path.read_bytes()
            workspace.start()
            status = workspace.request('/api/ring/status')
            self.assertTrue(status['ok'], status)
            self.assertIsNone(status['attempt'])
            workspace.stop()
            self.assertEqual(path.read_bytes(), original)
            self.assertEqual(json.loads(path.read_text())['attempts'][0]['closedOutcome'], 'pass')
        finally:
            workspace.close()

    def test_unsupported_storage_version_is_not_rewritten(self):
        workspace = Workspace(seed_attempts='malformed')
        self.addCleanup(workspace.close)
        path = workspace.root / 'Review sessions/.attempts.json'
        path.write_text(json.dumps({'version': 2, 'attempts': []}))
        original = path.read_bytes()
        workspace.start()
        self.assertFalse(workspace.request('/api/ring/status')['ok'])
        workspace.stop()
        self.assertEqual(path.read_bytes(), original)

    def test_attempt_recency_survives_restart_and_controls_focus(self):
        older = crafted_attempt('older', updatedAt='2026-10-18T10:00:00.000')
        newer = crafted_attempt('newer', updatedAt='2026-10-19T11:00:00.000')
        workspace = Workspace(seed_attempts={'attempts': [older, newer]})
        self.addCleanup(workspace.close)
        workspace.start()
        self.assertEqual(workspace.request('/api/ring/status')['attempt']['id'], 'newer')
        workspace.stop()
        workspace.start()
        self.assertEqual(workspace.request('/api/ring/status')['attempt']['id'], 'newer')

    def test_closed_legacy_attempt_migrates_to_an_empty_store(self):
        legacy = crafted_attempt('closed-legacy', closedOutcome='pass')
        workspace = Workspace(seed_attempts={'legacy': legacy})
        self.addCleanup(workspace.close)
        workspace.start()
        self.assertIsNone(workspace.request('/api/ring/status')['attempt'])
        self.assertEqual(json.loads((workspace.root / 'Review sessions/.attempts.json').read_text())['attempts'], [])

    def test_library_and_roadmap_anchor_use_latest_review_status(self):
        log = self.app.root / 'practice/review-log.md'
        log.write_text(log.read_text() + review_log_block('D01', '2026-10-18', '2026-10-21'))
        bootstrap = self.app.request('/api/bootstrap')
        bank_row = next(row for row in bootstrap['library']['banks'] if row['id'] == 'D01')
        anchor_row = next(row for row in bootstrap['roadmap'][0]['anchorRows'] if row['id'] == 'D01')
        self.assertEqual(bank_row['status'], 'drilling')
        self.assertEqual(anchor_row['status'], 'drilling')

    def test_empty_or_unparseable_lesson_index_reports_an_error(self):
        index = self.app.root / 'practice/lessons/cpp/index.md'
        index.write_text('# no lesson rows\n')
        library = self.app.request('/api/bootstrap')['library']
        self.assertEqual(library['lessons'], [])
        self.assertIn('lessonsError', library)

    def test_a_running_job_does_not_block_draft_saves_on_another_attempt(self):
        first = self.start()
        second = self.start('D02')
        started = self.app.request('/api/assistant/ask', {'text': '__slow__ what does this line do', 'mode': 'practice'})
        self.assertTrue(started['ok'], started)
        saved = self.app.request('/api/ring/save', {'attemptId': first['id'], 'answer': 'draft while busy'})
        self.assertTrue(saved['ok'], saved)
        busy = self.app.request('/api/assistant/ask', {'text': 'second question', 'mode': 'practice'})
        self.assertFalse(busy['ok'], busy)
        self.app.request('/api/assistant/cancel', {'jobId': started['jobId']})

    def test_library_payload_covers_problems_banks_and_lessons(self):
        library = self.app.request('/api/bootstrap')['library']
        self.assertTrue(library['ok'], library)
        self.assertEqual(library['counts']['problems'], 150, library['counts'])
        self.assertEqual(library['counts']['solved'], 1, library['counts'])
        self.assertEqual(library['counts']['lessons'], 12, library['counts'])
        self.assertEqual(library['counts']['banks'], len(library['banks']))
        self.assertGreaterEqual(library['counts']['banks'], 230, library['counts'])
        problems = {item['slug']: item for item in library['problems']}
        self.assertTrue(problems['two-integer-sum']['solved'])
        self.assertFalse(problems['fixture-problem-001']['solved'])
        deferred = [row for row in library['banks'] if row['deferred']]
        self.assertTrue(any(row['id'].startswith('AI-') for row in deferred))
        self.assertTrue(all(row['status'] != 'deferred' or row['deferred'] for row in library['banks']))
        curated = {row['id']: row for row in library['banks']}
        self.assertEqual(curated['D01']['exerciseKind'], 'output')
        lessons = {lesson['id']: lesson for lesson in library['lessons']}
        self.assertEqual(lessons['C01']['order'], 1)
        rungs = {rung['id']: rung for rung in lessons['C01']['rungs']}
        self.assertEqual(rungs['C01.1']['title'], 'one object, several names')
        self.assertTrue(lessons['C01']['title'])

    def test_roadmap_anchor_rows_resolve_and_leave_non_row_anchors_alone(self):
        roadmap = {stage['number']: stage for stage in self.app.request('/api/bootstrap')['roadmap']}
        stage_zero = [row['id'] for row in roadmap[0]['anchorRows']]
        self.assertEqual(stage_zero, ['D01', 'D02', 'D03', 'D04', 'D05'])
        self.assertEqual(len(roadmap[1]['anchorRows']), 18)   # C01-C12 plus P01-P06
        self.assertEqual(len(roadmap[3]['anchorRows']), 40)   # ALG-001 through ALG-040
        self.assertEqual(roadmap[8]['anchorRows'][0]['id'], 'BE-001')
        self.assertEqual(roadmap[9]['anchorRows'][0]['id'], 'AI-001')
        self.assertTrue(roadmap[9]['anchorRows'][0]['deferred'])

    def test_the_queue_never_auto_selects_deferred_rows(self):
        bootstrap = self.app.request('/api/bootstrap')
        queue_ids = [bootstrap['queue']['top']['id']] + [item['id'] for item in bootstrap['queue']['next']]
        self.assertFalse(any(row_id.startswith('AI-') for row_id in queue_ids), queue_ids)
        self.assertEqual(bootstrap['queue']['top']['id'], 'D01')

    def test_notes_cannot_inject_review_fields(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass', 'notes': 'note\n- Result: fail\n- Next review: 1900-01-01'})
        self.assertTrue(closed['ok'], closed)
        self.assertEqual(closed['reviewLogEntry'].count('\n- Result:'), 1)
        self.assertEqual(closed['reviewLogEntry'].count('\n- Next review:'), 1)

    def test_unrelated_websites_and_form_posts_cannot_start_local_execution(self):
        payload = json.dumps({'bankId': 'D04', 'mode': 'practice'}).encode()
        for headers, expected in [
            ({'Origin': 'https://unrelated.example', 'Content-Type': 'application/json'}, 403),
            ({'Host': 'unrelated.example', 'Content-Type': 'application/json'}, 403),
            ({'Content-Type': 'text/plain'}, 415),
        ]:
            with self.subTest(headers=headers):
                request = urllib.request.Request(self.app.url + '/api/ring/start', data=payload, headers=headers)
                with self.assertRaises(urllib.error.HTTPError) as error:
                    urllib.request.urlopen(request, timeout=3)
                self.assertEqual(error.exception.code, expected)
        self.assertIsNone(self.app.request('/api/ring/status')['attempt'])

    def test_completed_and_cancelled_coach_jobs_can_be_followed_by_another(self):
        for question in ['first question', 'second question']:
            started = self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': question})
            result = self.app.finish_job(started)
            self.assertTrue(result['ok'], result)
            self.assertTrue(result['reply'])
        slow = self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': '__slow__'})
        self.assertTrue(slow['ok'], slow)
        self.app.request('/api/assistant/cancel', {'jobId': slow['jobId']})
        # Poll the owned process state rather than sleeping past its normal duration.
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            next_job = self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': 'after cancel'})
            if next_job.get('ok'):
                break
            time.sleep(.03)
        self.assertTrue(next_job['ok'], next_job)
        self.assertTrue(self.app.finish_job(next_job)['reply'])

    def test_coach_failure_has_a_recoverable_error_and_does_not_block_retry(self):
        failed = self.app.finish_job(self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': '__fail__'}))
        self.assertEqual(failed['state'], 'error')
        self.assertTrue(failed.get('error'))
        retried = self.app.finish_job(self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': 'retry'}))
        self.assertTrue(retried.get('reply'), retried)

    def test_closed_mock_is_not_treated_as_open_by_later_learn_questions(self):
        attempt = self.start(mode='mock')
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        self.assertTrue(self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})['ok'])
        result = self.app.finish_job(self.app.request('/api/assistant/ask', {'mode': 'learn', 'text': 'new question'}))
        self.assertTrue(result.get('reply'), result)
        self.assertIsNone(self.app.request('/api/ring/status')['attempt'])
        self.app.stop()
        self.app.start()
        self.assertIsNone(self.app.request('/api/ring/status')['attempt'])
        self.assertEqual((self.app.root / 'practice/review-log.md').read_text().count('\n## '), 1)

    def test_repeated_autosaves_keep_elapsed_time_instead_of_restarting_it(self):
        attempt = self.start()
        # The passage of real time is the behavior under test, not a browser wait.
        for n in range(5):
            time.sleep(.35)
            result = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': str(n), 'paused': False})
            self.assertTrue(result['ok'], result)
        paused = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'paused': True})['attempt']
        self.assertGreaterEqual(paused['elapsedSeconds'], 1)
        self.assertLess(paused['remainingSeconds'], 720)
        self.app.stop()
        self.app.start()
        restored = self.app.request('/api/ring/status')['attempt']
        self.assertEqual(restored['elapsedSeconds'], paused['elapsedSeconds'])
        self.assertEqual(restored['remainingSeconds'], paused['remainingSeconds'])

    def test_short_pause_resume_cycles_preserve_fractional_elapsed_time(self):
        attempt = self.start()
        for _ in range(4):
            time.sleep(.35)
            paused = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'paused': True})
            self.assertTrue(paused['ok'], paused)
            resumed = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'paused': False})
            self.assertTrue(resumed['ok'], resumed)
        final = self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'paused': True})['attempt']
        self.assertGreaterEqual(final['elapsedSeconds'], 1, final)

    def test_judge_result_with_a_timeout_cannot_become_a_pass(self):
        self.app.stop()
        stub = self.app.root / 'judge-stub.py'
        stub.write_text('''#!/usr/bin/env python3
import json
print(json.dumps({'compiled':True,'results':[{'test':'001','status':'pass'},{'test':'002','status':'timeout'}], 'summary':{'passed':1,'failed':0,'timedOut':1,'totalMs':1000}}))
''')
        stub.chmod(0o755)
        self.app.judge_bin = stub
        self.app.start()
        attempt = self.start('D04')
        result = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'class Solution {};'}))
        self.assertNotEqual(result['feedback']['kind'], 'correct', result)
        self.assertNotEqual(result['feedback']['outcome'], 'pass', result)

    def test_late_draft_save_cannot_reopen_a_finished_attempt(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        self.assertTrue(self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})['ok'])
        self.assertFalse(self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'late response'})['ok'])
        self.assertFalse(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': 'late check'})['ok'])
        self.assertIsNone(self.app.request('/api/ring/status')['attempt'])

    def test_today_moves_to_the_next_untried_diagnostic_after_a_pass(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        bootstrap = self.app.request('/api/bootstrap')
        self.assertEqual(bootstrap['queue']['top']['id'], 'D01b', bootstrap['queue'])

    def test_show_answer_includes_the_actual_output_and_marks_the_attempt_guided(self):
        attempt = self.start()
        revealed = self.app.finish_job(self.app.request('/api/ring/help', {'attemptId': attempt['id'], 'kind': 'answer'}))
        expected = self.app.exercises['D01']['expectedOutput']
        self.assertIn(expected, revealed.get('reply', ''), revealed)
        checked = self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': expected})
        self.assertTrue(checked['ok'], checked)
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertIn('Attempt: guided', closed['reviewLogEntry'])

    def test_roadmap_has_future_steps_and_badges_come_from_completed_records(self):
        bootstrap = self.app.request('/api/bootstrap')
        self.assertGreaterEqual(len(bootstrap['roadmap']), 8)
        self.assertEqual(sum(step['state'] == 'Current step' for step in bootstrap['roadmap']), 1)
        self.assertFalse(any(badge['earned'] for badge in bootstrap['achievements']))

    def test_result_retry_after_log_failure_keeps_one_session_and_original_outcome(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        log = self.app.root / 'practice/review-log.md'
        log.unlink()
        log.mkdir()  # A real write failure, even when tests run with elevated file permissions.
        failed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertFalse(failed['ok'], failed)
        self.assertEqual(len(list((self.app.root / 'Review sessions').glob('session*.json'))), 1)
        log.rmdir()
        log.write_text('# Review log\n\n')
        self.app.stop()
        self.app.start()
        self.assertTrue(self.app.request('/api/ring/status')['attempt']['savingResult'])
        self.assertFalse(self.app.request('/api/ring/save', {'attemptId': attempt['id'], 'answer': 'late edit'})['ok'])
        retried = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'fail'})
        self.assertTrue(retried['ok'], retried)
        self.assertEqual(retried['summary']['outcome'], 'pass')
        self.assertEqual(len(list((self.app.root / 'Review sessions').glob('session*.json'))), 1)
        self.assertEqual(log.read_text().count('\n## '), 1)

    def test_close_attempt_reserves_session_name_before_first_persist_succeeds(self):
        first = self.start('D01')
        second = self.start('D02')
        for attempt in (first, second):
            expected = self.app.exercises[attempt['bankId']]['expectedOutput']
            self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': expected}))
        store = self.app.root / 'Review sessions/.attempts.json'
        store.unlink()
        store.mkdir()
        refused = self.app.request('/api/ring/close', {'attemptId': first['id'], 'outcome': 'pass'})
        self.assertFalse(refused['ok'], refused)
        store.rmdir()
        closed_second = self.app.request('/api/ring/close', {'attemptId': second['id'], 'outcome': 'pass'})
        self.assertTrue(closed_second['ok'], closed_second)
        retried_first = self.app.request('/api/ring/close', {'attemptId': first['id'], 'outcome': 'fail'})
        self.assertTrue(retried_first['ok'], retried_first)
        self.assertNotEqual(closed_second['sessionFile'], retried_first['sessionFile'])
        files = list((self.app.root / 'Review sessions').glob('session*.json'))
        self.assertEqual(len(files), 2)
        log = (self.app.root / 'practice/review-log.md').read_text()
        self.assertEqual(log.count('\n## '), 2)

    def test_cancelling_a_code_check_also_stops_the_running_solution(self):
        attempt = self.start('D04')
        pid_file = self.app.root / 'owned-solution.pid'
        source = '#include <fstream>\n#include <unistd.h>\n#include <vector>\n'
        source += 'class Solution { public: std::vector<int> twoSum(std::vector<int>&, int) {'
        source += 'std::ofstream(' + json.dumps(str(pid_file)) + ') << getpid() << std::endl; while (true) { ::pause(); } } };'
        job = self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': source})
        self.assertTrue(job['ok'], job)
        deadline = time.monotonic() + 12
        while time.monotonic() < deadline and not pid_file.exists():
            time.sleep(.03)
        self.assertTrue(pid_file.exists(), self.app.request('/api/assistant/job'))
        pid = int(pid_file.read_text().strip())
        self.app.request('/api/assistant/cancel', {'jobId': job['jobId']})
        gone = False
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                gone = True
                break
            time.sleep(.03)
        self.assertTrue(gone, 'The owned solution survived cancellation of its check')

    def test_reading_time_is_checkpointed_without_typing_or_status_requests(self):
        self.start()
        # Deliberately measure the checkpoint interval, with no intervening API calls.
        time.sleep(3.2)
        self.app.stop()
        self.app.start()
        restored = self.app.request('/api/ring/status')['attempt']
        self.assertTrue(restored['paused'])
        self.assertGreaterEqual(restored['elapsedSeconds'], 2)
        self.assertLessEqual(restored['remainingSeconds'], 718)
        self.assertEqual(restored['elapsedSeconds'] + restored['remainingSeconds'], 720)

    def test_queue_top_carries_reason_category_label_and_answer_kind(self):
        top = self.app.request('/api/bootstrap')['queue']['top']
        self.assertEqual(top['id'], 'D01')
        self.assertEqual(top['reasonCategory'], 'stage-anchor')
        self.assertEqual(top['reasonLabel'], 'Next in your current stage')
        self.assertEqual(top['answerKind'], 'output')

    def test_due_review_reason_comes_from_the_review_log(self):
        log = self.app.root / 'practice/review-log.md'
        # C01 has no curated exercise, so its answerKind falls back to explain.
        log.write_text(log.read_text() + review_log_block('C01', '2026-01-01', '2026-01-03'))
        self.app.stop()
        self.app.start()
        top = self.app.request('/api/bootstrap')['queue']['top']
        self.assertEqual(top['id'], 'C01')
        self.assertEqual(top['reasonCategory'], 'due-review')
        self.assertEqual(top['reasonLabel'], 'Due for another review')
        self.assertEqual(top['answerKind'], 'explain')

    def test_roadmap_exposes_stage_fields_and_solid_rule(self):
        bootstrap = self.app.request('/api/bootstrap')
        roadmap = bootstrap['roadmap']
        self.assertEqual(len(roadmap), 10)
        for stage in roadmap:
            for field in ('id', 'title', 'state', 'number', 'anchors', 'readyGate', 'defaultStatus',
                          'details', 'calibrationPrerequisite', 'gateEvaluated'):
                self.assertIn(field, stage, stage)
            self.assertIn(stage['state'], ('Current step', 'Earlier step', 'Up next', 'Optional'))
            self.assertFalse(stage['gateEvaluated'])
        self.assertEqual(sum(stage['state'] == 'Current step' for stage in roadmap), 1)
        current = roadmap[0]
        self.assertEqual(current['title'], 'Starting point')
        self.assertEqual(current['defaultStatus'], 'Current')
        self.assertEqual(current['anchors'], 'D01-D05')
        self.assertTrue(current['readyGate'])
        self.assertIn("C01.1", current['calibrationPrerequisite'])
        self.assertTrue(current['details'])
        self.assertTrue(roadmap[1]['details'])
        self.assertEqual([stage['calibrationPrerequisite'] for stage in roadmap[1:] if stage['calibrationPrerequisite']], [])
        meta = bootstrap['roadmapMeta']
        self.assertTrue(meta['ok'])
        self.assertEqual(meta['currentStage'], '0-diagnostic')
        self.assertEqual(meta['stageNumber'], 0)
        self.assertEqual(meta['stageName'], 'Diagnostic')
        self.assertEqual(meta['calibrationPrerequisite'], current['calibrationPrerequisite'])
        self.assertIn('three', meta['solidRuleSummary'])
        self.assertIn('independent reviews', meta['solidRuleSummary'])

    def test_closed_attempt_keeps_one_answer_excerpt_and_links_history(self):
        attempt = self.start()
        answer = self.app.exercises['D01']['expectedOutput']
        checked = self.app.finish_job(self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': answer}))
        self.assertTrue(checked['feedback']['verified'])
        closed = self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})
        self.assertTrue(closed['ok'], closed)
        log = (self.app.root / 'practice/review-log.md').read_text()
        self.assertEqual(log.count('; answer:'), 1)
        self.assertEqual(log.count('<!-- dojo-attempt:'), 1)
        self.assertIn('; attempt-id=' + attempt['id'], log)
        row = self.app.request('/api/bootstrap')['history'][0]
        self.assertTrue(row['isBankAttempt'])
        self.assertEqual(row['displayTitle'], self.app.exercises['D01']['title'])
        self.assertIn('answer: ' + ' '.join(answer.split()), row['evidenceExcerpt'])
        self.assertEqual(row['assistanceSummary'], 'none')

    def test_ambiguous_same_day_entries_leave_the_evidence_link_empty(self):
        attempt = self.start()
        self.app.request('/api/ring/check', {'attemptId': attempt['id'], 'answer': self.app.exercises['D01']['expectedOutput']})
        self.assertTrue(self.app.request('/api/ring/close', {'attemptId': attempt['id'], 'outcome': 'pass'})['ok'])
        log = self.app.root / 'practice/review-log.md'
        log.write_text(log.read_text() + review_log_block('D01', date.today().isoformat(), '2026-10-21', 'duplicate-entry'))
        row = self.app.request('/api/bootstrap')['history'][0]
        self.assertEqual(row['evidenceExcerpt'], '')
        self.assertEqual(row['assistanceSummary'], '')

    def test_legacy_sessions_get_a_stored_title_and_no_bank_evidence(self):
        generated = self.app.request('/api/generate-test', {'modeType': 'preset', 'presetName': 'Light Review',
                                                            'selectedCategories': ['Arrays & Hashing']})
        self.assertTrue(generated['ok'], generated)
        slugs = [question['slug'] for question in generated['questions']]
        saved = self.app.request('/api/save-session', {'elapsedSeconds': 4,
                                                       'results': [{'slug': slug, 'result': 'solved clean'} for slug in slugs]})
        self.assertTrue(saved['ok'], saved)
        row = self.app.request('/api/bootstrap')['history'][0]
        self.assertFalse(row['isBankAttempt'])
        self.assertEqual(row['displayTitle'], 'Two Sum')
        self.assertEqual(row['evidenceExcerpt'], '')
        self.assertEqual(row['assistanceSummary'], '')
        # An old record whose stored title is only the identifier falls back to mode and count.
        path = self.app.root / 'Review sessions' / row['fileName']
        record = json.loads(path.read_text())
        record['questions'][0]['title'] = record['questions'][0]['slug']
        path.write_text(json.dumps(record))
        self.app.stop()
        self.app.start()
        fallback = self.app.request('/api/bootstrap')['history'][0]
        self.assertEqual(fallback['displayTitle'], 'Light Review · 1 question')


if __name__ == '__main__':
    unittest.main()
